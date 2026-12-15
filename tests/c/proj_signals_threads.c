/* Signals and threads the way xz (its signal pipe, SIGALRM progress timer
 * and multi-threaded encoder with mutexes, condition variables and
 * pthread_sigmask) and Lua's interpreter (sigaction for SIGINT) use them:
 * a handler installed with sigaction writing a volatile sig_atomic_t, a
 * handler with SA_SIGINFO, signals blocked and delivered on unblocking,
 * worker threads sharing a counter under a mutex, a condition variable
 * with a timed wait on CLOCK_MONOTONIC, and per-thread signal masks. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static volatile sig_atomic_t got_usr1;
static volatile sig_atomic_t info_signo;
static volatile sig_atomic_t info_code_user;

static void on_usr1(int sig)
{
    got_usr1 = sig;
}

static void on_usr2(int sig, siginfo_t *info, void *uctx)
{
    (void)sig;
    (void)uctx;
    info_signo = info->si_signo;
    info_code_user = info->si_code == SI_USER || info->si_code == SI_TKILL;
}

/* Workers: each adds its share under the mutex; the last one signals. */
struct shared {
    pthread_mutex_t lock;
    pthread_cond_t done;
    uint64_t total;
    int finished;
    int workers;
};

struct job {
    struct shared *s;
    uint64_t from, to;
};

static void *worker(void *arg)
{
    struct job *j = arg;
    uint64_t sum = 0;
    for (uint64_t i = j->from; i < j->to; i++)
        sum += i * i;
    pthread_mutex_lock(&j->s->lock);
    j->s->total += sum;
    if (++j->s->finished == j->s->workers)
        pthread_cond_signal(&j->s->done);
    pthread_mutex_unlock(&j->s->lock);
    return j;
}

int main(void)
{
    struct sigaction sa;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sa.sa_handler = on_usr1;
    CHECK(sigaction(SIGUSR1, &sa, NULL) == 0);
    raise(SIGUSR1);
    CHECK(got_usr1 == SIGUSR1);

    struct sigaction si;
    sigemptyset(&si.sa_mask);
    si.sa_flags = SA_SIGINFO;
    si.sa_sigaction = on_usr2;
    CHECK(sigaction(SIGUSR2, &si, NULL) == 0);
    kill(getpid(), SIGUSR2);
    CHECK(info_signo == SIGUSR2);
    CHECK(info_code_user);

    /* Blocked, pending, delivered when unblocked. */
    sigset_t set, old;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    got_usr1 = 0;
    CHECK(pthread_sigmask(SIG_BLOCK, &set, &old) == 0);
    raise(SIGUSR1);
    CHECK(got_usr1 == 0);
    sigset_t pending;
    sigpending(&pending);
    CHECK(sigismember(&pending, SIGUSR1));
    CHECK(pthread_sigmask(SIG_SETMASK, &old, NULL) == 0);
    CHECK(got_usr1 == SIGUSR1);

    /* Threads. */
    enum { N = 4, PER = 1000 };
    struct shared s;
    pthread_mutex_init(&s.lock, NULL);
    pthread_condattr_t ca;
    pthread_condattr_init(&ca);
    pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&s.done, &ca);
    s.total = 0;
    s.finished = 0;
    s.workers = N;
    struct job jobs[N];
    pthread_t tid[N];
    for (int i = 0; i < N; i++) {
        jobs[i] = (struct job){&s, (uint64_t)i * PER, (uint64_t)(i + 1) * PER};
        CHECK(pthread_create(&tid[i], NULL, worker, &jobs[i]) == 0);
    }
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += 20;
    pthread_mutex_lock(&s.lock);
    int rc = 0;
    while (s.finished < N && rc != ETIMEDOUT)
        rc = pthread_cond_timedwait(&s.done, &s.lock, &until);
    pthread_mutex_unlock(&s.lock);
    CHECK(rc == 0);
    for (int i = 0; i < N; i++) {
        void *ret;
        CHECK(pthread_join(tid[i], &ret) == 0);
        CHECK(ret == &jobs[i]);
    }
    uint64_t want = 0;
    for (uint64_t i = 0; i < (uint64_t)N * PER; i++)
        want += i * i;
    CHECK(s.total == want);

    /* A timed wait that expires. */
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_nsec += 1000000;
    if (until.tv_nsec >= 1000000000) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000;
    }
    pthread_mutex_lock(&s.lock);
    CHECK(pthread_cond_timedwait(&s.done, &s.lock, &until) == ETIMEDOUT);
    pthread_mutex_unlock(&s.lock);
    pthread_cond_destroy(&s.done);
    pthread_mutex_destroy(&s.lock);
    return failures != 0;
}
