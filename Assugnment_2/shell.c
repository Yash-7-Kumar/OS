#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <stdbool.h> // Required for 'true' in C

int main() {
    
    do {
        char str[1000]; 
        printf("Enter command: ");
        fflush(stdout);
        
        if (fgets(str, sizeof(str), stdin) == NULL) {
            break;
        }

        str[strcspn(str, "\n")] = '\0'; 

        if (strcmp(str, "exit") == 0) {
            break;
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

            close(pipefd[0]);

            dup2(pipefd[1], STDOUT_FILENO); 
            close(pipefd[1]);

            char* args[] = {str, NULL};
            execvp(args[0], args);

            perror("Exec failed");
            exit(1);
        } 
        else {

            close(pipefd[1]); 

            printf("--- Captured Output Start ---\n");

            int bytes_read;
            while ((bytes_read = read(pipefd[0], buffer, sizeof(buffer) - 1)) > 0) {
                buffer[bytes_read] = '\0';
                printf("%s", buffer);
            }

            printf("--- Captured Output End ---\n");

            close(pipefd[0]);
            wait(NULL); 
        }

    } while (true);
    
    return 0;
}
