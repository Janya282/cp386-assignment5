

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <pthread.h>

static int n = 0;   // number of customers
static int m = 0;   // number of resource types

static int *available   = NULL; 
static int **maximum    = NULL; 
static int **allocation = NULL; 
static int **need       = NULL; 

static pthread_mutex_t bank_mutex = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t turn_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  turn_cv    = PTHREAD_COND_INITIALIZER;
static int *safe_seq   = NULL;  
static int  current_turn = 0;  



static int **alloc_matrix(int rows, int cols) {
    int **mat = malloc(rows * sizeof(int *));
    if (!mat) { perror("malloc"); exit(EXIT_FAILURE); }
    for (int i = 0; i < rows; i++) {
        mat[i] = calloc(cols, sizeof(int));
        if (!mat[i]) { perror("calloc"); exit(EXIT_FAILURE); }
    }
    return mat;
}

static void free_matrix(int **mat, int rows) {
    if (!mat) return;
    for (int i = 0; i < rows; i++) free(mat[i]);
    free(mat);
}


static void print_vector(const char *label, int *v, int len) {
    printf("%s:\n", label);
    for (int j = 0; j < len; j++) printf("%d ", v[j]);
    printf("\n");
}

static void print_matrix(const char *label, int **mat, int rows, int cols) {
    printf("%s:\n", label);
    for (int i = 0; i < rows; i++) {
        for (int j = 0; j < cols; j++) printf("%d ", mat[i][j]);
        printf("\n");
    }
}

static void print_status(void) {
    print_vector("Available Resources", available, m);
    print_matrix("Maximum Resources", maximum, n, m);
    print_matrix("Allocated Resources", allocation, n, m);
    print_matrix("Need Resources", need, n, m);
}


// Determines whether the system is in a safe state. If it is, the   
// order in which customers can finish is written into 'sequence'.    
// Returns 1 if safe, 0 otherwise.     

static int is_safe_state(int *work_init, int **alloc, int **nd,
                          int *sequence) {
    int *work   = malloc(m * sizeof(int));
    int *finish = calloc(n, sizeof(int));
    if (!work || !finish) { perror("malloc"); exit(EXIT_FAILURE); }

    for (int j = 0; j < m; j++) work[j] = work_init[j];

    int count = 0;
    while (count < n) {
        int found = 0;
        for (int i = 0; i < n; i++) {
            if (finish[i]) continue;

            int can_proceed = 1;
            for (int j = 0; j < m; j++) {
                if (nd[i][j] > work[j]) { can_proceed = 0; break; }
            }

            if (can_proceed) {
                for (int j = 0; j < m; j++) work[j] += alloc[i][j];
                finish[i] = 1;
                sequence[count++] = i;
                found = 1;
            }
        }
        if (!found) break; // no customer could proceed (unsafe)
    }

    int safe = (count == n);

    free(work);
    free(finish);
    return safe;
}


// RQ command


static void request_resources(int cust, int *request) {
    if (cust < 0 || cust >= n) {
        printf("Invalid customer number.\n");
        return;
    }

    pthread_mutex_lock(&bank_mutex);

    // request must not exceed the customer's declared need
    for (int j = 0; j < m; j++) {
        if (request[j] > need[cust][j]) {
            printf("Error: customer %d has exceeded its maximum need.\n", cust);
            pthread_mutex_unlock(&bank_mutex);
            return;
        }
    }

    // request must not exceed what is currently available 
    for (int j = 0; j < m; j++) {
        if (request[j] > available[j]) {
            printf("State is unsafe, request denied (not enough resources available).\n");
            pthread_mutex_unlock(&bank_mutex);
            return;
        }
    }

    // pretend to allocate, then run the safety algorithm
    for (int j = 0; j < m; j++) {
        available[j]      -= request[j];
        allocation[cust][j] += request[j];
        need[cust][j]      -= request[j];
    }

    int *sequence = malloc(n * sizeof(int));
    int safe = is_safe_state(available, allocation, need, sequence);

    if (safe) {
        printf("State is safe, and request is satisfied\n");
    } else {
        // Roll back the tentative allocation
        for (int j = 0; j < m; j++) {
            available[j]      += request[j];
            allocation[cust][j] -= request[j];
            need[cust][j]      += request[j];
        }
        printf("State is unsafe, request denied\n");
    }

    free(sequence);
    pthread_mutex_unlock(&bank_mutex);
}


// RL command


static void release_resources(int cust, int *release) {
    if (cust < 0 || cust >= n) {
        printf("Invalid customer number.\n");
        return;
    }

    pthread_mutex_lock(&bank_mutex);

    for (int j = 0; j < m; j++) {
        if (release[j] > allocation[cust][j]) {
            printf("Error: customer %d cannot release more than it has allocated.\n", cust);
            pthread_mutex_unlock(&bank_mutex);
            return;
        }
    }

    for (int j = 0; j < m; j++) {
        allocation[cust][j] -= release[j];
        need[cust][j]       += release[j];
        available[j]        += release[j];
    }

    printf("The resources have been released successfully\n");

    pthread_mutex_unlock(&bank_mutex);
}


// Run command


typedef struct {
    int id;
} thread_arg_t;

static void *customer_thread(void *arg) {
    thread_arg_t *targ = (thread_arg_t *)arg;
    int id = targ->id;

    // Wait until it is this customers turn in the safe sequence
    pthread_mutex_lock(&turn_mutex);
    while (safe_seq[current_turn] != id) {
        pthread_cond_wait(&turn_cv, &turn_mutex);
    }
    pthread_mutex_unlock(&turn_mutex);

    pthread_mutex_lock(&bank_mutex);

    printf("--> Customer/Thread %d\n", id);

    printf("    Allocated resources: ");
    for (int j = 0; j < m; j++) printf(" %d", allocation[id][j]);
    printf("\n");

    printf("    Needed:");
    for (int j = 0; j < m; j++) printf(" %d", need[id][j]);
    printf("\n");

    printf("    Available: ");
    for (int j = 0; j < m; j++) printf(" %d", available[j]);
    printf("\n");

    // Request everything it still needs
    for (int j = 0; j < m; j++) {
        available[j]      -= need[id][j];
        allocation[id][j] += need[id][j];
        need[id][j]        = 0;
    }

    printf("    Thread has started\n");
    printf("    Thread has finished\n");
    printf("    Thread is releasing resources\n");

    // Release everything it holds
    for (int j = 0; j < m; j++) {
        available[j]      += allocation[id][j];
        allocation[id][j]  = 0;
        need[id][j]        = maximum[id][j];
    }

    printf("    New Available: ");
    for (int j = 0; j < m; j++) printf(" %d", available[j]);
    printf("\n");

    pthread_mutex_unlock(&bank_mutex);

    // Signal the next customer in the sequence 
    pthread_mutex_lock(&turn_mutex);
    current_turn++;
    pthread_cond_broadcast(&turn_cv);
    pthread_mutex_unlock(&turn_mutex);

    free(targ);
    return NULL;
}

static void run_customers(void) {
    pthread_mutex_lock(&bank_mutex);

    safe_seq = malloc(n * sizeof(int));
    int safe = is_safe_state(available, allocation, need, safe_seq);

    if (!safe) {
        printf("The current state is not safe. No safe sequence exists; cannot Run.\n");
        free(safe_seq);
        safe_seq = NULL;
        pthread_mutex_unlock(&bank_mutex);
        return;
    }

    printf("Safe Sequence is:");
    for (int i = 0; i < n; i++) printf(" %d", safe_seq[i]);
    printf("\n");

    pthread_mutex_unlock(&bank_mutex);

    current_turn = 0;

    pthread_t *threads = malloc(n * sizeof(pthread_t));
    for (int i = 0; i < n; i++) {
        thread_arg_t *targ = malloc(sizeof(thread_arg_t));
        targ->id = i;
        pthread_create(&threads[i], NULL, customer_thread, targ);
    }
    for (int i = 0; i < n; i++) {
        pthread_join(threads[i], NULL);
    }

    free(threads);
    free(safe_seq);
    safe_seq = NULL;
}


// Input file parsing


static void load_maximum_from_file(const char *filename) {
    FILE *fp = fopen(filename, "r");
    if (!fp) {
        fprintf(stderr, "Error: could not open '%s'\n", filename);
        exit(EXIT_FAILURE);
    }

    // count non-blank lines = number of customers
    char line[1024];
    n = 0;
    while (fgets(line, sizeof(line), fp)) {
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p != '\0') n++;
    }

    if (n == 0) {
        fprintf(stderr, "Error: '%s' contains no data.\n", filename);
        fclose(fp);
        exit(EXIT_FAILURE);
    }

    maximum    = alloc_matrix(n, m);
    allocation = alloc_matrix(n, m);
    need       = alloc_matrix(n, m);

    rewind(fp);
    int row = 0;
    while (row < n && fgets(line, sizeof(line), fp)) {
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '\0') continue; // skip blank lines

        char *token = strtok(line, " \t\r\n,");
        for (int j = 0; j < m; j++) {
            if (!token) {
                fprintf(stderr,
                        "Error: line %d in '%s' does not contain %d values.\n",
                        row + 1, filename, m);
                exit(EXIT_FAILURE);
            }
            maximum[row][j] = atoi(token);
            need[row][j]    = maximum[row][j]; 
            token = strtok(NULL, " \t\r\n,");
        }
        row++;
    }

    fclose(fp);
}


// Command loop


static void to_upper_str(char *s) {
    for (; *s; s++) *s = toupper((unsigned char)*s);
}

static void print_invalid(void) {
    printf("Invalid input, use one of RQ, RL, Status, Run, Exit\n");
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <avail_1> <avail_2> ... <avail_m>\n", argv[0]);
        return EXIT_FAILURE;
    }

    m = argc - 1;
    available = malloc(m * sizeof(int));
    for (int j = 0; j < m; j++) available[j] = atoi(argv[j + 1]);

    load_maximum_from_file("sample_in_banker.txt");

    printf("Number of Customers: %d\n", n);
    printf("Currently Available resources:");
    for (int j = 0; j < m; j++) printf(" %d", available[j]);
    printf("\n");

    printf("Maximum resources from file:\n");
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < m; j++) printf("%d ", maximum[i][j]);
        printf("\n");
    }

    char line[1024];
    while (1) {
        printf("Enter Command: ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) break; // EOF 

        char buf[1024];
        strncpy(buf, line, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';

        char *tokens[64];
        int ntok = 0;
        char *tok = strtok(buf, " \t\r\n");
        while (tok && ntok < 64) {
            tokens[ntok++] = tok;
            tok = strtok(NULL, " \t\r\n");
        }

        if (ntok == 0) continue; 

        char cmd[32];
        strncpy(cmd, tokens[0], sizeof(cmd) - 1);
        cmd[sizeof(cmd) - 1] = '\0';
        to_upper_str(cmd);

        if (strcmp(cmd, "EXIT") == 0) {
            printf("Exiting program.\n");
            break;
        } else if (strcmp(cmd, "STATUS") == 0) {
            print_status();
        } else if (strcmp(cmd, "RUN") == 0) {
            run_customers();
        } else if (strcmp(cmd, "RQ") == 0) {
            if (ntok != m + 2) {
                print_invalid();
                continue;
            }
            int cust = atoi(tokens[1]);
            int *req = malloc(m * sizeof(int));
            int bad = 0;
            for (int j = 0; j < m; j++) {
                req[j] = atoi(tokens[j + 2]);
                if (req[j] < 0) bad = 1;
            }
            if (bad || cust < 0 || cust >= n) {
                print_invalid();
            } else {
                request_resources(cust, req);
            }
            free(req);
        } else if (strcmp(cmd, "RL") == 0) {
            if (ntok != m + 2) {
                print_invalid();
                continue;
            }
            int cust = atoi(tokens[1]);
            int *rel = malloc(m * sizeof(int));
            int bad = 0;
            for (int j = 0; j < m; j++) {
                rel[j] = atoi(tokens[j + 2]);
                if (rel[j] < 0) bad = 1;
            }
            if (bad || cust < 0 || cust >= n) {
                print_invalid();
            } else {
                release_resources(cust, rel);
            }
            free(rel);
        } else {
            print_invalid();
        }
    }

    free(available);
    free_matrix(maximum, n);
    free_matrix(allocation, n);
    free_matrix(need, n);

    return EXIT_SUCCESS;
}
