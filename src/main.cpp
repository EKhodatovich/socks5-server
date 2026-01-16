#include <asio/post.hpp>
#include <asio/thread_pool.hpp>
#include <csignal>
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <cstring>
#include <asio.hpp>
#include <unistd.h>
#include <cstdlib>


namespace   
{ 
    // Empty stream, which ignores all output
    class NullStream : public std::ostream {
    public:
        NullStream() : std::ostream(nullptr) {}
        template<typename T>
        NullStream& operator<<(const T&) { return *this; }
        NullStream& operator<<(std::ostream& (*)(std::ostream&)) { return *this; }
    };

    int g_socket = -1;
    asio::thread_pool* g_pool = nullptr;
    NullStream null_stream;
    volatile sig_atomic_t g_shutdown_requested = 0;

    constexpr int SOCKS5_PORT = 1080;
    constexpr int MAX_QUEUE_SIZE = 32;
    constexpr int BUFFER_SIZE = 4096;
}

#ifdef DEBUG
#define DEBUG_INFO std::cout
#else
#define DEBUG_INFO null_stream
#endif

void signal_handler(int signo)
{
    g_shutdown_requested = 1;
}

void relay_poll(int client_fd, int server_fd) 
{
    char buffer[BUFFER_SIZE];

    struct pollfd fds[2];
    fds[0] = { client_fd, POLLIN, 0 };
    fds[1] = { server_fd, POLLIN, 0 };

    bool client_open = true;
    bool server_open = true;

    while (!g_shutdown_requested && (client_open || server_open)) 
    {
        int rc = poll(fds, 2, -1);
        if (rc < 0) 
        {
            if (errno == EINTR)
            {
                continue;
            }
            break;
        }

        /* client -> server */
        if (client_open && (fds[0].revents & POLLIN)) 
        {
            ssize_t n = read(client_fd, buffer, sizeof(buffer));
            if (n <= 0) 
            {
                if (errno == EINTR)
                {
                    continue;
                }
                shutdown(server_fd, SHUT_WR);
                client_open = false;
                fds[0].events = 0;
            } 
            else 
            {
                if (write(server_fd, buffer, n) <= 0) 
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    break;
                }
            }
        }

        /* server -> client */
        if (server_open && (fds[1].revents & POLLIN)) 
        {
            ssize_t n = read(server_fd, buffer, sizeof(buffer));
            if (n <= 0) 
            {
                if (errno == EINTR)
                {
                    continue;
                }
                shutdown(client_fd, SHUT_WR);
                server_open = false;
                fds[1].events = 0;
            }
            else 
            {
                if (write(client_fd, buffer, n) <= 0) 
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    break;
                }
            }
        }

        /* errors / hangups */
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL) ||
            fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) 
        {
            break;
        }
    }
}


void handle_client(int client_fd) 
{
    char buffer[BUFFER_SIZE];


    // Read client hello
    ssize_t bytes_read = read(client_fd, buffer, BUFFER_SIZE-1);
    if (bytes_read == -1)
    {
        std::cerr << "Error reading from client socket" << std::endl;
        close(client_fd);
        return;
    }
    DEBUG_INFO << "Received client hello"<< std::endl;


    // Check client hello
    // Check protocol version
    if (buffer[0] != 0x05) 
    {
        std::cerr << "Error protocol version: got " << static_cast<int>(buffer[0]) << ", expected " << static_cast<int>(0x05) << std::endl;
        close(client_fd);
        return;
    }
    // Check client hello length
    if (buffer[1] == 0) 
    {
        std::cerr << "Client hello too short" << std::endl;
        close(client_fd);
        return;
    }
    // Check authentication methods
    bool authentication_method_supported = false;
    for (int i = 0; i < buffer[1]; i++) 
    {
        if (buffer[2 + i] == 0x00) 
        {
            authentication_method_supported = true;
            break;
        }
    }
    if (!authentication_method_supported) 
    {
        std::cerr << "No supported authentication methods" << std::endl;
        close(client_fd);
        return;
    }

    // Send server hello with no authentication method
    const char server_hello[] = {0x05, 0x00};
    ssize_t bytes_written = write(client_fd, server_hello, sizeof(server_hello));
    if (bytes_written == -1)
    {
        std::cerr << "Error writing to client socket" << std::endl;
        close(client_fd);
        return;
    }
    DEBUG_INFO << "Sent server hello to client" << std::endl;


    // Read client request
    bytes_read = read(client_fd, buffer, BUFFER_SIZE-1);
    if (bytes_read == -1)
    {
        std::cerr << "Error reading from client socket" << std::endl;
        close(client_fd);
        return;
    }
    DEBUG_INFO << "Received Request: " << bytes_read << " bytes" << std::endl;
    DEBUG_INFO << "VER=" << static_cast<int>(buffer[0]) 
               << ", CMD=" << static_cast<int>(buffer[1])
               << ", RSV=" << static_cast<int>(buffer[2])
               << ", ATYP=" << static_cast<int>(buffer[3]) << std::endl;
    

    // Check client request length
    if (bytes_read < 4) 
    {
        std::cerr << "Request too short" << std::endl;
        const char error_reply[] = {0x05, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        write(client_fd, error_reply, sizeof(error_reply));
        close(client_fd);
        return;
    }

    
    // Check client request version and command
    if (buffer[0] != 0x05 || buffer[1] != 0x01) 
    {
        std::cerr << "Bad request: VER=" << static_cast<int>(buffer[0]) 
                  << ", CMD=" << static_cast<int>(buffer[1]) << std::endl;
        const char error_reply[] = {0x05, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        write(client_fd, error_reply, sizeof(error_reply));
        close(client_fd);
        return;
    }
    

    // Check client request address type
    if (buffer[3] != 0x01) 
    {
        std::cerr << "Unsupported address type: " << static_cast<int>(buffer[3]) 
                  << " (only IPv4=0x01 is supported)" << std::endl;
        const char error_reply[] = {0x05, 0x08, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        write(client_fd, error_reply, sizeof(error_reply));
        close(client_fd);
        return;
    }
    

    // Check client request length considering address length
    if (bytes_read < 10) 
    {
        std::cerr << "Request too short for IPv4 address" << std::endl;
        const char error_reply[] = {0x05, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        write(client_fd, error_reply, sizeof(error_reply));
        close(client_fd);
        return;
    }


    // Open server socket
    int server_fd;
    if ((server_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) 
    {
        std::cerr << "Server socket creation failed: " << strerror(errno) << std::endl;
        const char error_reply[] = {0x05, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        write(client_fd, error_reply, sizeof(error_reply));
        close(client_fd);
        return;
    }


    struct sockaddr_in serv_addr;
    // Assign address
    memcpy(&serv_addr.sin_addr.s_addr, buffer + 4, 4);
    // Assign port
    uint16_t server_port;
    memcpy(&server_port, buffer + 8, 2);
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = server_port;

    // Save address and port in messages format
    uint16_t readable_server_port = ntohs(server_port);
    char readable_addr[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &serv_addr.sin_addr.s_addr, readable_addr, INET_ADDRSTRLEN);
    DEBUG_INFO << "Connecting to " << readable_addr << ":" << readable_server_port << std::endl;


    // Connect to server socket
    if (connect(server_fd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) 
    {
        std::cerr << "Server connection failed to " << readable_addr << ":" << readable_server_port 
                  << ": " << strerror(errno) << std::endl;
        // Send error reply to client
        const char error_reply[] = {0x05, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        write(client_fd, error_reply, sizeof(error_reply));
        close(server_fd);
        close(client_fd);
        return;
    }


    // Send success reply to client
    const char success_reply[] = {0x05, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    ssize_t reply_written = write(client_fd, success_reply, sizeof(success_reply));
    if (reply_written < 0) 
    {
        std::cerr << "Error sending reply to client" << std::endl;
        close(server_fd);
        close(client_fd);
        return;
    }
    DEBUG_INFO << "Sent success reply to client, starting data relay" << std::endl;

    if (g_shutdown_requested) 
    {
        shutdown(server_fd, SHUT_RD);
        shutdown(client_fd, SHUT_WR);
        close(server_fd);
        close(client_fd);
        return;
    }

    relay_poll(client_fd, server_fd);

    shutdown(server_fd, SHUT_RD);
    shutdown(client_fd, SHUT_WR);

    close(server_fd);
    close(client_fd);
    DEBUG_INFO << "Connection closed" << std::endl;
}

int main() {
    struct sigaction act = {0};
    act.sa_handler = signal_handler;

    if (sigaction(SIGINT, &act, nullptr) == -1 || 
        sigaction(SIGTERM, &act, nullptr) == -1)
    {
        throw std::system_error(errno, std::generic_category(), "Error setting signal handlers");
    }


    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == -1)
    {
        throw std::system_error(errno, std::generic_category(), "Error creating socket");
    } 
    g_socket = sock;

    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(SOCKS5_PORT);
    server_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(g_socket, (struct sockaddr *)&server_addr, sizeof(server_addr)) == -1)
    {
        throw std::system_error(errno, std::generic_category(), "Error binding socket");
    }

    if (listen(g_socket, MAX_QUEUE_SIZE) == -1)
    {
        throw std::system_error(errno, std::generic_category(), "Error listening socket");
    }

    asio::thread_pool pool(MAX_QUEUE_SIZE);
    g_pool = &pool;
    while (!g_shutdown_requested)
    {
        struct sockaddr_in client_addr{};
        socklen_t client_addrlen = sizeof(client_addr);
        
        int client_fd = accept(g_socket, (struct sockaddr*)&client_addr, &client_addrlen);
        if (client_fd == -1) 
        {
            if (g_shutdown_requested)
            {
                break;
            }
            if (errno == EINTR)
            {
                continue;
            }
            throw std::system_error(errno, std::generic_category(), "Error accepting connection");
        }
        asio::post(pool, [client_fd]() {
            handle_client(client_fd);
        });
    }

    if (g_socket != -1)
    {
        shutdown(g_socket, SHUT_RDWR);
        close(g_socket);
    }
    if (g_pool != nullptr)
    {
        g_pool->stop();
        g_pool->join();
    }

    return 0;
}
