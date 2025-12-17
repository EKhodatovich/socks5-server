#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>

#define SOCKS5_PORT 1080
#define BUFFER_SIZE 4096

int main() {
    std::cout << "SOCKS5 Server - Minimal Implementation" << std::endl;
    
    // Create socket
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == 0) {
        std::cerr << "Failed to create socket" << std::endl;
        return -1;
    }
    
    // Set socket options
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt))) {
        std::cerr << "Failed to set socket options" << std::endl;
        close(server_fd);
        return -1;
    }
    
    // Bind socket to port
    struct sockaddr_in address;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(SOCKS5_PORT);
    
    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        std::cerr << "Failed to bind socket" << std::endl;
        close(server_fd);
        return -1;
    }
    
    // Start listening
    if (listen(server_fd, 3) < 0) {
        std::cerr << "Failed to listen on socket" << std::endl;
        close(server_fd);
        return -1;
    }
    
    std::cout << "SOCKS5 server listening on port " << SOCKS5_PORT << std::endl;
    
    // Accept connections in a loop
    while (true) {
        int client_fd;
        struct sockaddr_in client_address;
        socklen_t client_len = sizeof(client_address);
        
        client_fd = accept(server_fd, (struct sockaddr *)&client_address, &client_len);
        if (client_fd < 0) {
            std::cerr << "Failed to accept connection" << std::endl;
            continue;
        }
        
        std::cout << "New connection from " << inet_ntoa(client_address.sin_addr) 
                  << ":" << ntohs(client_address.sin_port) << std::endl;
        
        // TODO: Handle SOCKS5 protocol handshake and data relay
        // For now, just close the connection
        close(client_fd);
    }
    
    close(server_fd);
    return 0;
}