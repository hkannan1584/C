/**
 * @file
 * @brief Multi-client chat client using select() for I/O multiplexing
 * @details
 * This client connects to the multi-client chat server and can send/receive
 * messages simultaneously using select() for I/O multiplexing.
 * It monitors both stdin (keyboard input) and the socket (server messages).
 *
 * Features:
 * - Simultaneous send and receive without threading
 * - Uses select() to monitor both stdin and socket
 * - Clean disconnect on "exit" command
 * - Cross-platform (Windows/Unix) support
 *
 * @see tcp_multiclient_select_server.c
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

#define BUFFER_SIZE 1024   /**< max. characters per message */
#define PORT 9000          /**< port number to connect to */
#define SA struct sockaddr /**< shortname for sockaddr */

#ifdef _WIN32
/** Cleanup function will be automatically called on program exit */
void cleanup() { WSACleanup(); }
#endif

/**
 * Main client function using select() for I/O multiplexing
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

    int sockfd, valread, activity, max_sd;
    struct sockaddr_in servaddr;
    char buffer[BUFFER_SIZE];
    fd_set readfds;

    // Create socket
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd == -1)
    {
        perror("Socket creation failed");
        exit(EXIT_FAILURE);
    }
    printf("Socket successfully created\n");

    // Setup server address structure
    bzero(&servaddr, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = inet_addr("127.0.0.1");
    servaddr.sin_port = htons(PORT);

    // Connect to server
    if (connect(sockfd, (SA *)&servaddr, sizeof(servaddr)) != 0)
    {
        perror("Connection to server failed");
        exit(EXIT_FAILURE);
    }
    printf("Connected to server on port %d\n", PORT);

    // Receive and display welcome message
    bzero(buffer, BUFFER_SIZE);
    valread = read(sockfd, buffer, BUFFER_SIZE);
    if (valread > 0)
    {
        buffer[valread] = '\0';
        printf("%s\n", buffer);
    }

    printf("You can now start chatting. Type 'exit' to quit.\n\n");

    // Main client loop using select()
    while (1)
    {
        // Clear the socket set
        FD_ZERO(&readfds);

        // Add stdin (file descriptor 0) to the set
#ifdef _WIN32
        // Note: On Windows, select() doesn't work with stdin
        // This is a known limitation. We use a simpler approach for Windows.
        // For production code, you'd use threads or overlapped I/O.
        FD_SET(sockfd, &readfds);
        max_sd = sockfd;

        // Set a timeout for select so we can check stdin periodically
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 100000;  // 100ms timeout

        activity = select(max_sd + 1, &readfds, NULL, NULL, &tv);
#else
        // Unix/Linux: select() works with stdin
        FD_SET(STDIN_FILENO, &readfds);
        FD_SET(sockfd, &readfds);
        max_sd = sockfd;

        // Wait indefinitely for activity
        activity = select(max_sd + 1, &readfds, NULL, NULL, NULL);
#endif

        if (activity < 0)
        {
            perror("select error");
            break;
        }

#ifndef _WIN32
        // Check if there's user input from stdin (Unix/Linux only)
        if (FD_ISSET(STDIN_FILENO, &readfds))
        {
            bzero(buffer, BUFFER_SIZE);

            // Read user input
            if (fgets(buffer, BUFFER_SIZE, stdin) != NULL)
            {
                // Send message to server
                if (send(sockfd, buffer, strlen(buffer), 0) < 0)
                {
                    perror("Send failed");
                    break;
                }

                // Check if user wants to exit
                if (strncmp(buffer, "exit", 4) == 0)
                {
                    printf("Disconnecting from server...\n");
                    break;
                }
            }
        }
#else
        // Windows: Use non-blocking check for stdin using kbhit() alternative
        // For simplicity, we'll prompt for input if no socket activity
        if (activity == 0)
        {
            // Timeout occurred, check if input is available
            // Note: This is a simplified approach. Production code should use threads.
            printf("Enter message: ");
            fflush(stdout);

            bzero(buffer, BUFFER_SIZE);
            if (fgets(buffer, BUFFER_SIZE, stdin) != NULL)
            {
                if (send(sockfd, buffer, strlen(buffer), 0) < 0)
                {
                    perror("Send failed");
                    break;
                }

                if (strncmp(buffer, "exit", 4) == 0)
                {
                    printf("Disconnecting from server...\n");
                    break;
                }
            }
        }
#endif

        // Check if there's data from the server socket
        if (FD_ISSET(sockfd, &readfds))
        {
            bzero(buffer, BUFFER_SIZE);
            valread = read(sockfd, buffer, BUFFER_SIZE);

            if (valread == 0)
            {
                // Server disconnected
                printf("\nServer disconnected. Exiting...\n");
                break;
            }
            else if (valread > 0)
            {
                // Display message from server/other clients
                buffer[valread] = '\0';
                printf("%s", buffer);
                fflush(stdout);
            }
            else
            {
                perror("Read error");
                break;
            }
        }
    }

    // Close socket and exit
    close(sockfd);
    printf("Connection closed.\n");
    return 0;
}
