/**
 * @file
 * @brief Multi-client chat server using select() for I/O multiplexing
 * @details
 * This server can handle multiple clients simultaneously using select() system call.
 * It broadcasts messages from one client to all other connected clients.
 * Uses I/O multiplexing to handle multiple connections without threading or forking.
 *
 * Features:
 * - Handles up to MAX_CLIENTS simultaneous connections
 * - Broadcasts messages to all connected clients
 * - Gracefully handles client disconnections
 * - Cross-platform (Windows/Unix) support
 *
 * @see tcp_multiclient_select_client.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#define bzero(b, len) \
    (memset((b), '\0', (len)), (void)0) /**< BSD name not in windows */
#define read(a, b, c) recv(a, b, c, 0)  /**< map BSD name to Winsock */
#define write(a, b, c) send(a, b, c, 0) /**< map BSD name to Winsock */
#define close closesocket               /**< map BSD name to Winsock */
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define MAX_CLIENTS 30     /**< maximum number of simultaneous clients */
#define BUFFER_SIZE 1024   /**< max. characters per message */
#define PORT 9000          /**< port number to connect to */
#define SA struct sockaddr /**< shortname for sockaddr */

#ifdef _WIN32
/** Cleanup function will be automatically called on program exit */
void cleanup() { WSACleanup(); }
#endif

/**
 * Broadcast a message to all connected clients except the sender
 * @param client_sockets array of client socket descriptors
 * @param max_clients maximum number of clients
 * @param sender_socket socket descriptor of the message sender
 * @param buffer message buffer to broadcast
 * @param buffer_len length of the message buffer
 */
void broadcast_message(int *client_sockets, int max_clients, int sender_socket,
                      char *buffer, int buffer_len)
{
    for (int i = 0; i < max_clients; i++)
    {
        // Send to all connected clients except the sender
        if (client_sockets[i] != 0 && client_sockets[i] != sender_socket)
        {
            if (send(client_sockets[i], buffer, buffer_len, 0) < 0)
            {
                perror("Broadcast send failed");
            }
        }
    }
}

/**
 * Main server function using select() for I/O multiplexing
 */
int main()
{
#ifdef _WIN32
    // Windows requires Winsock initialization
    WSADATA wsData;
    if (WSAStartup(MAKEWORD(2, 2), &wsData) != 0)
    {
        perror("WSA Startup error: \n");
        return 0;
    }
    atexit(cleanup);  // register at-exit function
#endif

    int master_socket, new_socket, client_sockets[MAX_CLIENTS];
    int max_sd, sd, activity, valread;
    struct sockaddr_in servaddr, cli;
    char buffer[BUFFER_SIZE];

    // Set of socket descriptors for select()
    fd_set readfds;

    // Initialize all client sockets to 0 (not in use)
    for (int i = 0; i < MAX_CLIENTS; i++)
    {
        client_sockets[i] = 0;
    }

    // Create master socket
    master_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (master_socket == -1)
    {
        perror("Socket creation failed");
        exit(EXIT_FAILURE);
    }
    printf("Master socket created successfully\n");

    // Set socket to allow multiple connections (reuse address)
    int opt = 1;
#ifdef _WIN32
    if (setsockopt(master_socket, SOL_SOCKET, SO_REUSEADDR,
                   (char *)&opt, sizeof(opt)) < 0)
#else
    if (setsockopt(master_socket, SOL_SOCKET, SO_REUSEADDR,
                   (void *)&opt, sizeof(opt)) < 0)
#endif
    {
        perror("setsockopt failed");
        exit(EXIT_FAILURE);
    }

    // Setup server address structure
    bzero(&servaddr, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = htonl(INADDR_ANY);
    servaddr.sin_port = htons(PORT);

    // Bind socket to port
    if (bind(master_socket, (SA *)&servaddr, sizeof(servaddr)) != 0)
    {
        perror("Socket bind failed");
        exit(EXIT_FAILURE);
    }
    printf("Socket successfully bound to port %d\n", PORT);

    // Start listening for connections (queue up to 5 pending connections)
    if (listen(master_socket, 5) != 0)
    {
        perror("Listen failed");
        exit(EXIT_FAILURE);
    }
    printf("Server listening on port %d...\n", PORT);
    printf("Waiting for connections...\n\n");

    unsigned int addrlen = sizeof(cli);

    // Main server loop
    while (1)
    {
        // Clear the socket set
        FD_ZERO(&readfds);

        // Add master socket to set
        FD_SET(master_socket, &readfds);
        max_sd = master_socket;

        // Add child sockets to set
        for (int i = 0; i < MAX_CLIENTS; i++)
        {
            sd = client_sockets[i];

            // If valid socket descriptor, add to read list
            if (sd > 0)
            {
                FD_SET(sd, &readfds);
            }

            // Track highest file descriptor number (needed for select)
            if (sd > max_sd)
            {
                max_sd = sd;
            }
        }

        // Wait for activity on any socket (blocking call)
        activity = select(max_sd + 1, &readfds, NULL, NULL, NULL);

        if (activity < 0)
        {
            perror("select error");
            continue;
        }

        // Check if something happened on master socket (new connection)
        if (FD_ISSET(master_socket, &readfds))
        {
            new_socket = accept(master_socket, (SA *)&cli, &addrlen);
            if (new_socket < 0)
            {
                perror("Accept failed");
                continue;
            }

            printf("New connection: socket fd=%d, IP=%s, Port=%d\n",
                   new_socket, inet_ntoa(cli.sin_addr), ntohs(cli.sin_port));

            // Send welcome message to new client
            char *welcome_msg = "Welcome to the chat server! Type your messages.\n";
            if (send(new_socket, welcome_msg, strlen(welcome_msg), 0) != strlen(welcome_msg))
            {
                perror("Send welcome message failed");
            }

            // Add new socket to array of sockets
            int added = 0;
            for (int i = 0; i < MAX_CLIENTS; i++)
            {
                if (client_sockets[i] == 0)
                {
                    client_sockets[i] = new_socket;
                    printf("Added to client list at index %d\n\n", i);
                    added = 1;
                    break;
                }
            }

            if (!added)
            {
                char *reject_msg = "Server full. Connection rejected.\n";
                send(new_socket, reject_msg, strlen(reject_msg), 0);
                close(new_socket);
                printf("Connection rejected: server full\n\n");
            }
        }

        // Check all client sockets for incoming data
        for (int i = 0; i < MAX_CLIENTS; i++)
        {
            sd = client_sockets[i];

            if (FD_ISSET(sd, &readfds))
            {
                // Clear buffer
                bzero(buffer, BUFFER_SIZE);

                // Read incoming message
                valread = read(sd, buffer, BUFFER_SIZE);

                // Check if client disconnected
                if (valread == 0)
                {
                    // Client disconnected
                    getpeername(sd, (SA *)&cli, &addrlen);
                    printf("Client disconnected: IP=%s, Port=%d\n\n",
                           inet_ntoa(cli.sin_addr), ntohs(cli.sin_port));

                    close(sd);
                    client_sockets[i] = 0;
                }
                else if (valread > 0)
                {
                    // Message received from client
                    buffer[valread] = '\0';  // Null-terminate

                    // Get client info for display
                    getpeername(sd, (SA *)&cli, &addrlen);
                    printf("Message from %s:%d - %s",
                           inet_ntoa(cli.sin_addr), ntohs(cli.sin_port), buffer);

                    // Create formatted message with sender info
                    char broadcast_buffer[BUFFER_SIZE + 100];
                    snprintf(broadcast_buffer, sizeof(broadcast_buffer),
                            "[%s:%d]: %s", inet_ntoa(cli.sin_addr),
                            ntohs(cli.sin_port), buffer);

                    // Broadcast message to all other clients
                    broadcast_message(client_sockets, MAX_CLIENTS, sd,
                                    broadcast_buffer, strlen(broadcast_buffer));
                }
                else
                {
                    perror("Read error");
                }
            }
        }
    }

    // Cleanup (unreachable in this implementation, but good practice)
    close(master_socket);
    return 0;
}
