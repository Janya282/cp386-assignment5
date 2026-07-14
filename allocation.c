/*
 * allocation.c
 * CP386 Assignment 5 - Question 2
 *
 * Contiguous memory allocation manager.
 * Implements First Fit (F), Best Fit (B), and Worst Fit (W) algorithms.
 * Also supports compaction (C), release (RL), status report (Status), and Exit.
 *
 * Usage: ./allocation <memory_size_in_bytes>
 * Example: ./allocation 1048576
 *
 * NOTE: Best Fit has been implemented as the primary algorithm.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BLOCKS 1024   /* maximum number of memory segments (holes + allocations) */
#define MAX_NAME   32     /* maximum process name length */

/* ------------------------------------------------------------------
 * Data structures
 * ------------------------------------------------------------------ */

typedef enum { FREE, ALLOCATED } BlockType;

typedef struct {
    long start;           /* starting byte address */
    long size;            /* size in bytes */
    BlockType type;
    char name[MAX_NAME];  /* process name (only meaningful when ALLOCATED) */
} Block;

static Block mem[MAX_BLOCKS];
static int   num_blocks = 0;
static long  total_memory = 0;

/* ------------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------------ */

/* Print the current memory layout (Status command) */
static void print_status(void)
{
    long alloc_total = 0, free_total = 0;
    for (int i = 0; i < num_blocks; i++) {
        if (mem[i].type == ALLOCATED) alloc_total += mem[i].size;
        else                           free_total  += mem[i].size;
    }

    printf("Partitions [Allocated memory = %ld]:\n", alloc_total);
    for (int i = 0; i < num_blocks; i++) {
        if (mem[i].type == ALLOCATED) {
            printf("Address [%ld:%ld] Process %s\n",
                   mem[i].start, mem[i].start + mem[i].size - 1, mem[i].name);
        }
    }
    printf("\n");
    printf("Holes [Free memory = %ld]:\n", free_total);
    for (int i = 0; i < num_blocks; i++) {
        if (mem[i].type == FREE) {
            printf("Address [%ld:%ld] len = %ld\n",
                   mem[i].start, mem[i].start + mem[i].size - 1, mem[i].size);
        }
    }
}

/* Merge any adjacent FREE blocks (called after a release) */
static void merge_holes(void)
{
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int i = 0; i < num_blocks - 1; i++) {
            if (mem[i].type == FREE && mem[i+1].type == FREE) {
                /* merge i and i+1 */
                mem[i].size += mem[i+1].size;
                /* shift everything left */
                for (int j = i+1; j < num_blocks - 1; j++)
                    mem[j] = mem[j+1];
                num_blocks--;
                changed = 1;
                break;
            }
        }
    }
}

/* ------------------------------------------------------------------
 * RQ - Request memory
 * ------------------------------------------------------------------ */
static void request(const char *pname, long size, char algo)
{
    int best_idx = -1;

    if (algo == 'F') {
        /* First Fit: first hole >= size */
        for (int i = 0; i < num_blocks; i++) {
            if (mem[i].type == FREE && mem[i].size >= size) {
                best_idx = i;
                break;
            }
        }
    }
    else if (algo == 'B') {
        /* Best Fit: smallest hole >= size */
        long best_delta = total_memory + 1; /* sentinel: larger than any hole */
        int hole_idx = 0;
        for (int i = 0; i < num_blocks; i++) {
            if (mem[i].type == FREE) {
                long delta = mem[i].size - size;
                printf("index = %d delta = %ld best delta = %ld\n",
                       hole_idx, delta, best_delta);
                if (delta >= 0 && delta < best_delta) {
                    best_delta = delta;
                    best_idx   = i;
                }
                hole_idx++;
            }
        }
    }
    else if (algo == 'W') {
        /* Worst Fit: largest hole */
        long worst_delta = -1;
        for (int i = 0; i < num_blocks; i++) {
            if (mem[i].type == FREE && mem[i].size >= size) {
                long delta = mem[i].size - size;
                if (delta > worst_delta) {
                    worst_delta = delta;
                    best_idx    = i;
                }
            }
        }
    }
    else {
        printf("Unknown algorithm '%c'. Use F, B, or W.\n", algo);
        return;
    }

    if (best_idx == -1) {
        printf("No hole of sufficient size\n");
        return;
    }

    Block *hole = &mem[best_idx];
    long remainder = hole->size - size;

    if (remainder == 0) {
        /* Perfect fit: just convert the hole to an allocated block */
        hole->type = ALLOCATED;
        strncpy(hole->name, pname, MAX_NAME - 1);
        hole->name[MAX_NAME - 1] = '\0';
    }
    else {
        /* Split: insert a new ALLOCATED block and shrink the hole */
        if (num_blocks >= MAX_BLOCKS) {
            printf("Error: too many memory segments\n");
            return;
        }
        /* Shift blocks after best_idx right by one */
        for (int j = num_blocks; j > best_idx; j--)
            mem[j] = mem[j-1];
        num_blocks++;

        /* New allocated block at best_idx */
        mem[best_idx].start = hole->start; /* hole is now mem[best_idx+1] */
        mem[best_idx].size  = size;
        mem[best_idx].type  = ALLOCATED;
        strncpy(mem[best_idx].name, pname, MAX_NAME - 1);
        mem[best_idx].name[MAX_NAME - 1] = '\0';

        /* Adjust the remaining hole (now at best_idx + 1) */
        mem[best_idx + 1].start += size;
        mem[best_idx + 1].size   = remainder;
    }

    printf("Successfully allocated %ld to process %s\n", size, pname);
}

/* ------------------------------------------------------------------
 * RL - Release memory
 * ------------------------------------------------------------------ */
static void release(const char *pname)
{
    printf("releasing memory for process %s\n", pname);

    int found = 0;
    for (int i = 0; i < num_blocks; i++) {
        if (mem[i].type == ALLOCATED && strcmp(mem[i].name, pname) == 0) {
            mem[i].type = FREE;
            mem[i].name[0] = '\0';
            found = 1;
        }
    }

    if (!found) {
        printf("Error: process %s not found\n", pname);
        return;
    }

    merge_holes();
    printf("Successfully released memory for process %s\n", pname);
}

/* ------------------------------------------------------------------
 * C - Compact memory
 * ------------------------------------------------------------------ */
static void compact(void)
{
    /* Collect all allocated blocks in order */
    long cursor = 0;
    for (int i = 0; i < num_blocks; i++) {
        if (mem[i].type == ALLOCATED) {
            mem[i].start = cursor;
            cursor += mem[i].size;
        }
    }

    /* Rebuild the block list: all allocated blocks first, one big hole at end */
    Block new_mem[MAX_BLOCKS];
    int   new_n = 0;
    for (int i = 0; i < num_blocks; i++) {
        if (mem[i].type == ALLOCATED) {
            new_mem[new_n] = mem[i];
            new_mem[new_n].start = 0; /* will be set below */
            new_n++;
        }
    }

    /* Assign contiguous addresses */
    long addr = 0;
    for (int i = 0; i < new_n; i++) {
        new_mem[i].start = addr;
        addr += new_mem[i].size;
    }

    /* Append one hole for the remaining free memory */
    long free_size = total_memory - addr;
    if (free_size > 0) {
        new_mem[new_n].start = addr;
        new_mem[new_n].size  = free_size;
        new_mem[new_n].type  = FREE;
        new_mem[new_n].name[0] = '\0';
        new_n++;
    }

    memcpy(mem, new_mem, new_n * sizeof(Block));
    num_blocks = new_n;

    printf("Compaction process is successful\n");
}

/* ------------------------------------------------------------------
 * main
 * ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Usage: %s <memory_size>\n", argv[0]);
        return 1;
    }

    total_memory = atol(argv[1]);
    if (total_memory <= 0) {
        printf("Error: memory size must be a positive integer\n");
        return 1;
    }

    /* Initialize: one big free hole spanning all memory */
    mem[0].start   = 0;
    mem[0].size    = total_memory;
    mem[0].type    = FREE;
    mem[0].name[0] = '\0';
    num_blocks = 1;

    printf("Here, the Best Fit approach has been implemented and the allocated %ld bytes of memory.\n",
           total_memory);

    char line[256];
    while (1) {
        printf("allocator>");
        fflush(stdout);

        if (fgets(line, sizeof(line), stdin) == NULL)
            break;

        /* Strip trailing newline */
        line[strcspn(line, "\r\n")] = '\0';

        /* Tokenise */
        char *tok = strtok(line, " \t");
        if (tok == NULL) continue;

        /* ---- RQ ---- */
        if (strcmp(tok, "RQ") == 0) {
            char *pname = strtok(NULL, " \t");
            char *ssize = strtok(NULL, " \t");
            char *salgo = strtok(NULL, " \t");
            if (!pname || !ssize || !salgo) {
                printf("Usage: RQ <process> <size> <F|B|W>\n");
                continue;
            }
            long sz = atol(ssize);
            if (sz <= 0) {
                printf("Error: size must be a positive integer\n");
                continue;
            }
            char algo = salgo[0];
            request(pname, sz, algo);
        }

        /* ---- RL ---- */
        else if (strcmp(tok, "RL") == 0) {
            char *pname = strtok(NULL, " \t");
            if (!pname) {
                printf("Usage: RL <process>\n");
                continue;
            }
            release(pname);
        }

        /* ---- C (compact) ---- */
        else if (strcmp(tok, "C") == 0) {
            compact();
        }

        /* ---- Status ---- */
        else if (strcmp(tok, "Status") == 0) {
            print_status();
        }

        /* ---- Exit ---- */
        else if (strcmp(tok, "Exit") == 0) {
            break;
        }

        else {
            printf("Invalid input, use one of RQ, RL, C, Status, Exit\n");
        }
    }

    return 0;
}
