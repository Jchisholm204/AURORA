/**
 * @file heatdis_aurora.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF AtomicChat OpenCode
 * @brief Heat distribution benchmark with AURORA checkpoint/restart
 * @version 0.1
 * @date Created: 2026-04-12
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#include "aul.h"
#include "heatdis.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
    This sample application is based on the heat distribution code
    originally developed within the FTI project: github.com/leobago/fti
*/

static const unsigned int CKPT_FREQ = ITER_TIMES / 3;

void initData(int nbLines, int M, int rank, double *h) {
    int i, j;
    for (i = 0; i < nbLines; i++) {
        for (j = 0; j < M; j++) {
            h[(i * M) + j] = 0;
        }
    }
    if (rank == 0) {
        for (j = (M * 0.1); j < (M * 0.9); j++) {
            h[j] = 100;
        }
    }
}

double doWork(int numprocs, int rank, int M, int nbLines, double *g,
              double *h) {
    int i, j;
    MPI_Request req1[2], req2[2];
    MPI_Status status1[2], status2[2];
    double localerror;
    localerror = 0;
    for (i = 0; i < nbLines; i++) {
        for (j = 0; j < M; j++) {
            h[(i * M) + j] = g[(i * M) + j];
        }
    }
    if (rank > 0) {
        MPI_Isend(g + M, M, MPI_DOUBLE, rank - 1, WORKTAG, MPI_COMM_WORLD,
                  &req1[0]);
        MPI_Irecv(h, M, MPI_DOUBLE, rank - 1, WORKTAG, MPI_COMM_WORLD,
                  &req1[1]);
    }
    if (rank < numprocs - 1) {
        MPI_Isend(g + ((nbLines - 2) * M), M, MPI_DOUBLE, rank + 1, WORKTAG,
                  MPI_COMM_WORLD, &req2[0]);
        MPI_Irecv(h + ((nbLines - 1) * M), M, MPI_DOUBLE, rank + 1, WORKTAG,
                  MPI_COMM_WORLD, &req2[1]);
    }
    if (rank > 0) {
        MPI_Waitall(2, req1, status1);
    }
    if (rank < numprocs - 1) {
        MPI_Waitall(2, req2, status2);
    }
    for (i = 1; i < (nbLines - 1); i++) {
        for (j = 0; j < M; j++) {
            g[(i * M) + j] =
                0.25 * (h[((i - 1) * M) + j] + h[((i + 1) * M) + j] +
                        h[(i * M) + j - 1] + h[(i * M) + j + 1]);
            if (localerror < fabs(g[(i * M) + j] - h[(i * M) + j])) {
                localerror = fabs(g[(i * M) + j] - h[(i * M) + j]);
            }
        }
    }
    if (rank == (numprocs - 1)) {
        for (j = 0; j < M; j++) {
            g[((nbLines - 1) * M) + j] = g[((nbLines - 2) * M) + j];
        }
    }
    return localerror;
}

int main(int argc, char *argv[]) {
    int rank, nbProcs, nbLines, i, M, arg;
    double wtime, *h, *g, memSize, localerror, globalerror = 1;

    if (argc < 3) {
        printf("Usage: <mem_in_mb> <toml_config>\n");
        for (int i = 1; i < argc; i++) {
            printf("\t%s", argv[i]);
        }
        printf("\n");
        exit(1);
    }

    const char prog_name[AUL_NAME_LEN];
    memset((char *) prog_name, 0, sizeof(prog_name));
    strcpy((char *) prog_name, "heatdis");

    MPI_Init(&argc, &argv);
    MPI_Comm_size(MPI_COMM_WORLD, &nbProcs);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);

    if (sscanf(argv[1], "%d", &arg) != 1) {
        printf("Wrong memory size! See usage\n");
        exit(3);
    }

    aul_configuration_t aul_conf = AUL_CONFIG_DEFAULT;
    aul_conf.rank = rank;
    aul_conf.opt_group_id = 0;
    aul_conf.opt_group_size = nbProcs;
    // argv[2]: AURORA TOML config (persistent path, backend, logging)
    aul_conf.opt_toml_config = argv[2];

    TIME_REGION("Init", rank) {
        if (AUL_Init(&aul_conf) != 0) {
            printf("Error initializing AURORA! Aborting...\n");
            exit(2);
        }
    }

    M = (int) sqrt((double) (arg * 1024.0 * 1024.0 * nbProcs) /
                   (2 * sizeof(double))); // two matrices needed
    nbLines = (M / nbProcs) + 3;
    h = (double *) malloc(sizeof(double) * M * nbLines);
    g = (double *) malloc(sizeof(double) * M * nbLines);
    initData(nbLines, M, rank, g);
    memSize = M * nbLines * 2 * sizeof(double) / (1024 * 1024);

    if (rank == 0)
        printf("Local data size is %d x %d = %f MB (%d).\n", M, nbLines,
               memSize, arg);
    if (rank == 0)
        printf("Target precision : %f \n", PRECISION);
    if (rank == 0)
        printf("Maximum number of iterations : %d \n", ITER_TIMES);

    TIME_REGION("Memory Reg", rank) {
        AUL_Mem_protect(0, &i, 1 * sizeof(int));
        AUL_Mem_protect(1, h, M * nbLines * sizeof(double));
        AUL_Mem_protect(2, g, M * nbLines * sizeof(double));
    }

    wtime = MPI_Wtime();
    // Use -1 for latest version found
    int version_local = AUL_Test(-1, prog_name);
    printf("Proc %d latest verion = %d (-1 not found)\n", rank, version_local);
    int version_global = 0;
    (void) MPI_Allreduce(&version_local, &version_global, 1, MPI_INT, MPI_MIN,
                         MPI_COMM_WORLD);
    if (version_local != version_global) {
        version_local = AUL_Test(version_global, prog_name);
    }
    (void) MPI_Allreduce(&version_local, &version_global, 1, MPI_INT, MPI_MIN,
                         MPI_COMM_WORLD);
    if (version_local != version_global) {
        printf("%d Error restarting from checkpoint %d!\n", rank,
               version_global);
    }
    // MPI_Barrier(MPI_COMM_WORLD);
    if (version_global > 0) {
        printf("Previous checkpoint found at iteration %d, initiating "
               "restart...\n",
               version_global);
        // v can be any version, independent of what VELOC_Restart_test is
        // returning
        TIME_REGION("Restart", rank) {
            int v_restored = AUL_Restart(version_global, prog_name);
            if (v_restored != version_global) {
                printf("%d Error restarting from checkpoint %d! Aborting...\n",
                       rank, v_restored);
                exit(2);
            }
        }
        // MPI_Barrier(MPI_COMM_WORLD);
        printf("Done Restoring. %d\n", rank);
    } else
        i = 0;
    while (i < ITER_TIMES) {
        localerror = doWork(nbProcs, rank, M, nbLines, g, h);
        if (((i % ITER_OUT) == 0) && (rank == 0))
            printf("Step : %d, error = %f\n", i, globalerror);
        if ((i % REDUCE) == 0)
            MPI_Allreduce(&localerror, &globalerror, 1, MPI_DOUBLE, MPI_MAX,
                          MPI_COMM_WORLD);
        if (globalerror < PRECISION)
            break;
        i++;
        if (i % CKPT_FREQ == 0)
            TIME_REGION("Checkpoint", rank) {
                if (AUL_Checkpoint(i, prog_name) != 0) {
                    printf("Error checkpointing! Aborting...\n");
                    exit(2);
                }
            }
    }
    if (rank == 0)
        printf("Execution finished in %lf seconds.\n", MPI_Wtime() - wtime);

    // Waits for checkpoint to finish
    // Deregisters the RMA regions
    AUL_Mem_unprotect(0);
    MPI_Barrier(MPI_COMM_WORLD);
    AUL_Mem_unprotect(1);
    AUL_Mem_unprotect(2);
    free(h);
    free(g);
    AUL_Finalize();
    MPI_Finalize();
    return 0;
}
