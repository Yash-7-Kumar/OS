#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <stdbool.h>

#define MAX_ARGS 64

int main() {
    do {
        char str[1000];
        printf("Enter command: ");
        fflush(stdout);

        if (fgets(str, sizeof(str), stdin) == NULL) {
            break;
        }

        // Remove newline character
        str[strcspn(str, "\n")] = '\0';

        if (strcmp(str, "exit") == 0) {
            break;
        }

        // Array to hold the command and its arguments
        char *args[MAX_ARGS];
        int arg_count = 0;

        // Tokenize the input string into separate arguments
        char *token = strtok(str, " ");
        while (token != NULL && arg_count < MAX_ARGS - 1) {
            args[arg_count++] = token;
            token = strtok(NULL, " ");
        }
        args[arg_count] = NULL; // execvp requires a NULL-terminated array

        // If user just pressed enter, skip execution
        if (arg_count == 0) {
            continue;
        }

        int pipefd[2];
        char buffer[256];

        if (pipe(pipefd) == -1) {
            perror("Pipe failed");
            return 1;
        }

        pid_t pid = fork();
        if (pid < 0) {
            perror("Fork failed");
            return 1;
        } 
        else if (pid == 0) {
            // Child Process
            close(pipefd[0]);               // Close unused read end
            dup2(pipefd[1], STDOUT_FILENO); // Redirect stdout to pipe write end
            close(pipefd[1]);               // Close original write end

            execvp(args[0], args);          // Execute the parsed command
            perror("Exec failed");
            exit(1);
        } 
        else {
            // Parent Process
            close(pipefd[1]);               // Close unused write end
            printf("--- Captured Output Start ---\n");

            int bytes_read;
            while ((bytes_read = read(pipefd[0], buffer, sizeof(buffer) - 1)) > 0) {
                buffer[bytes_read] = '\0';
                printf("%s", buffer);
            }
            printf("--- Captured Output End ---\n");

            close(pipefd[0]);               // Close read end
            wait(NULL);                     // Reap child process
        }

    } while (true);

    return 0;
}
