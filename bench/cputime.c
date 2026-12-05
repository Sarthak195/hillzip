// cputime: run a command with stdin/stdout redirected to files, repeat it, and
// report the child's CPU time (user+sys, microsecond resolution via wait4).
// usage: cputime IN OUT REPS MINSEC TIMEOUT cmd [args...]
// Runs at least once, then repeats while runs < REPS and summed time < MINSEC.
// Prints: "<min_seconds> <runs> <exit_status>"; exit_status 128+N = killed by signal N.
// TIMEOUT (seconds, 0 = none) is enforced with alarm() in the child, which survives exec.
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 7) { fprintf(stderr, "usage: cputime IN OUT REPS MINSEC TIMEOUT cmd...\n"); return 2; }
    const char *in = argv[1], *out = argv[2];
    int reps = atoi(argv[3]), tmo = atoi(argv[5]);
    double minsec = atof(argv[4]), best = -1, total = 0;
    int runs = 0, status = 0;
    while (runs == 0 || (runs < reps && total < minsec)) {
        pid_t p = fork();
        if (p < 0) { perror("fork"); return 2; }
        if (p == 0) {
            int fi = open(in, O_RDONLY), fo = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fi < 0 || fo < 0) _exit(127);
            dup2(fi, 0); dup2(fo, 1); close(fi); close(fo);
            if (tmo > 0) alarm((unsigned)tmo);
            execvp(argv[6], argv + 6);
            _exit(127);
        }
        struct rusage ru;
        if (wait4(p, &status, 0, &ru) < 0) { perror("wait4"); return 2; }
        double t = ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
        total += t; runs++;
        if (best < 0 || t < best) best = t;
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) break;
    }
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    printf("%.6f %d %d\n", best, runs, code);
    return 0;
}
