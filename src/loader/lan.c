/*
 * lan.c - see lan.h.
 */
#define _GNU_SOURCE
#include "lan.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define PROTO     1
#define MAGIC     0x424c4452u   /* "RDLB" */
#define HEADER    14            /* magic, protocol, type, session, checksum */
#define MAXPACKET 1400
#define SILENT_S  4.0           /* not heard for that long: gone */
#define START_S   4.0           /* to confirm the start */

enum { P_CALL = 1,      /* host, to everyone: here's a game */
       P_JOIN,          /* player: who and how I am (again and again) */
       P_LOBBY,         /* host: the whole lobby */
       P_NO,            /* host: you can't join (full) */
       P_LEAVE,         /* both */
       P_GO,            /* host: start; your number */
       P_WENT };        /* player: starting */

static int ear = -1;            /* calls arrive here */
static int sock = -1;           /* everything else */
static uint32_t my_id;
static double t_call, t_say, t_start;
static struct sockaddr_in host_at;      /* joined: the host's lobby */
static double host_heard;

typedef struct { uint8_t b[MAXPACKET]; int n, at, bad; } packet;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static int base_port(void)
{
    const char *e = getenv("RDOOM_LAN_PORT");
    return e && atoi(e) > 0 ? atoi(e) + 1 : LAN_LOBBYPORT;
}

static void put(packet *p, uint64_t v, int bytes)
{
    while (bytes--) {
        if (p->n < MAXPACKET)
            p->b[p->n++] = (uint8_t)v;
        else
            p->bad = 1;
        v >>= 8;
    }
}

static uint64_t get(packet *p, int bytes)
{
    uint64_t v = 0;
    if (p->at + bytes > p->n) {
        p->bad = 1;
        p->at = p->n;
        return 0;
    }
    for (int i = 0; i < bytes; i++)
        v |= (uint64_t)p->b[p->at++] << (8 * i);
    return v;
}

static void put_s(packet *p, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    put(p, n, 1);
    while (n--)
        put(p, (uint8_t)*s++, 1);
}

/* (text from the network: cut to fit, nothing but printable characters) */
static void get_s(packet *p, char *out, size_t cap)
{
    size_t n = get(p, 1), k = 0;
    while (n--) {
        char c = (char)get(p, 1);
        if (k + 1 < cap)
            out[k++] = c >= ' ' && c < 127 ? c : '?';
    }
    out[k] = 0;
}

static uint32_t sum32(const uint8_t *b, int n, uint32_t h)
{
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

static void begin(packet *p, int type, uint32_t session)
{
    p->n = p->at = p->bad = 0;
    put(p, MAGIC, 4);
    put(p, PROTO, 1);
    put(p, (uint64_t)type, 1);
    put(p, session, 4);
    put(p, 0, 4);
}

static void send_to(packet *p, const struct sockaddr_in *to)
{
    if (p->bad || sock < 0)
        return;
    uint32_t h = sum32(p->b + HEADER, p->n - HEADER, sum32(p->b, 10, 2166136261u));
    for (int i = 0; i < 4; i++)
        p->b[10 + i] = (uint8_t)(h >> (8 * i));
    sendto(sock, p->b, (size_t)p->n, MSG_DONTWAIT, (const struct sockaddr *)to, sizeof(*to));
}

/* Everyone on every network we're on. (Not 255.255.255.255: without a
 * router there's no way out for it.) */
static void broadcast(packet *p)
{
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((uint16_t)base_port()) };
    const char *e = getenv("RDOOM_LAN_BCAST");      /* tests: 127.255.255.255 */
    if (e && *e) {
        inet_pton(AF_INET, e, &to.sin_addr);
        send_to(p, &to);
        return;
    }
    struct ifaddrs *all, *i;
    if (getifaddrs(&all) != 0)
        return;
    for (i = all; i; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP) &&
            (i->ifa_flags & IFF_BROADCAST) && i->ifa_broadaddr) {
            to.sin_addr = ((struct sockaddr_in *)(void *)i->ifa_broadaddr)->sin_addr;
            send_to(p, &to);
        }
    freeifaddrs(all);
}

static int receive(int fd, packet *p, struct sockaddr_in *from, int *type, uint32_t *session)
{
    for (;;) {
        socklen_t fl = sizeof(*from);
        ssize_t n = recvfrom(fd, p->b, MAXPACKET, MSG_DONTWAIT, (struct sockaddr *)from, &fl);
        if (n < 0) {
            if (errno == EINTR || errno == ECONNREFUSED)
                continue;
            return 0;
        }
        p->n = (int)n;
        p->at = p->bad = 0;
        if (n < HEADER || get(p, 4) != MAGIC || get(p, 1) != PROTO)
            continue;
        *type = (int)get(p, 1);
        *session = (uint32_t)get(p, 4);
        if (get(p, 4) != sum32(p->b + HEADER, p->n - HEADER, sum32(p->b, 10, 2166136261u)))
            continue;
        return 1;
    }
}

/* ---------------------------------------------------------------- the game */

static void put_game(packet *p, const lan_game *g)
{
    put_s(p, g->label);
    put_s(p, g->map);
    put(p, (uint64_t)g->mode, 1);
    put(p, (uint64_t)g->skill, 1);
    put(p, (uint64_t)(g->nomonsters | g->fast << 1 | g->respawn << 2), 1);
    put(p, (uint64_t)g->frags, 1);
    put(p, (uint64_t)g->minutes, 1);
    put(p, (uint64_t)g->rate, 1);
    put(p, (uint64_t)g->nfiles, 1);
    for (int i = 0; i < g->nfiles; i++) {
        put(p, (uint8_t)g->file[i].kind, 1);
        put(p, g->file[i].size, 4);
        put(p, g->file[i].sig, 8);
        put_s(p, g->file[i].name);
    }
}

static int get_game(packet *p, lan_game *g)
{
    memset(g, 0, sizeof(*g));
    get_s(p, g->label, sizeof(g->label));
    get_s(p, g->map, sizeof(g->map));
    g->mode = (int)get(p, 1);
    g->skill = (int)get(p, 1);
    int f = (int)get(p, 1);
    g->nomonsters = f & 1;
    g->fast = f >> 1 & 1;
    g->respawn = f >> 2 & 1;
    g->frags = (int)get(p, 1);
    g->minutes = (int)get(p, 1);
    g->rate = (int)get(p, 1);
    g->nfiles = (int)get(p, 1);
    if (p->bad || g->mode > LAN_ALTDM || g->skill > 4 || g->rate > LAN_SMOOTH ||
        g->nfiles < 1 || g->nfiles > LAN_FILES)
        return -1;
    for (int i = 0; i < g->nfiles; i++) {
        g->file[i].kind = (char)get(p, 1);
        g->file[i].size = (uint32_t)get(p, 4);
        g->file[i].sig = get(p, 8);
        get_s(p, g->file[i].name, sizeof(g->file[i].name));
        if (g->file[i].kind != (i ? g->file[i].kind == 'd' ? 'd' : 'w' : 'i'))
            return -1;
    }
    return p->bad ? -1 : 0;
}

int lan_sign(const char *path, uint32_t *size, uint64_t *sig)
{
    FILE *f = fopen(path, "rb");
    static __thread uint8_t buf[65536];
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    uint64_t h = 14695981039346656037ull ^ (uint64_t)n;
#define MIX(len) for (size_t k_ = 0; k_ < (len); k_++) h = (h ^ buf[k_]) * 1099511628211ull
    if (n <= 32 << 20) {
        rewind(f);
        for (size_t r; (r = fread(buf, 1, sizeof(buf), f)) > 0;)
            MIX(r);
    } else {
        for (int i = 0; i <= 512; i++) {        /* (the end: a WAD's directory) */
            long at = i == 512 ? n - (long)sizeof(buf) : n / 512 * i;
            fseek(f, at, SEEK_SET);
            size_t r = fread(buf, 1, i == 512 || i == 0 ? sizeof(buf) : 4096, f);
            MIX(r);
        }
    }
#undef MIX
    int bad = ferror(f);
    fclose(f);
    if (n < 0 || bad)
        return -1;
    *size = (uint32_t)n;
    *sig = h;
    return 0;
}

/* ---------------------------------------------------------------- sockets */

int lan_open(lan_lobby *l, const char *name, const char *version)
{
    int on = 1;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_ANY) };

    memset(l, 0, sizeof(*l));
    snprintf(l->self.name, sizeof(l->self.name), "%s", name);
    snprintf(l->version, sizeof(l->version), "%s", version);
    if (getrandom(&my_id, sizeof(my_id), GRND_NONBLOCK) != sizeof(my_id))
        my_id = (uint32_t)(now() * 1e6) ^ (uint32_t)getpid() << 16;
    if (ear >= 0)
        return 0;
    sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    ear = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (sock < 0 || ear < 0)
        goto fail;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    setsockopt(ear, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    if (bind(sock, (struct sockaddr *)&a, sizeof(a)) != 0)
        goto fail;
    a.sin_port = htons((uint16_t)base_port());
    if (bind(ear, (struct sockaddr *)&a, sizeof(a)) != 0)
        goto fail;
    l->state = LAN_LOOKING;
    return 0;
fail:
    fprintf(stderr, "loader: network: %s\n", strerror(errno));
    if (sock >= 0) close(sock);
    if (ear >= 0) close(ear);
    sock = ear = -1;
    return -1;
}

static void leave(lan_lobby *l)
{
    packet p;
    begin(&p, P_LEAVE, l->session);
    put(&p, my_id, 4);
    for (int k = 0; k < 3; k++) {
        if (l->state == LAN_HOSTING || l->state == LAN_STARTING)
            for (int i = 1; i < LAN_PLAYERS; i++)
                if (l->player[i].here)
                    send_to(&p, &l->player[i].addr);
        if (l->state == LAN_JOINED || (l->state == LAN_JOINING && host_at.sin_port))
            send_to(&p, &host_at);
    }
}

void lan_close(lan_lobby *l)
{
    if (l->state != LAN_GO)
        leave(l);
    if (sock >= 0) close(sock);
    if (ear >= 0) close(ear);
    sock = ear = -1;
    l->state = LAN_OFF;
}

void lan_look(lan_lobby *l)
{
    leave(l);
    l->state = LAN_LOOKING;
    l->nfound = 0;
    l->why[0] = 0;
    memset(l->player, 0, sizeof(l->player));
}

/* (from outside: something ended it) */
static void ended(lan_lobby *l, const char *why)
{
    l->state = LAN_LOOKING;
    l->nfound = 0;
    snprintf(l->why, sizeof(l->why), "%s", why);
    memset(l->player, 0, sizeof(l->player));
}

/* ---------------------------------------------------------------- hosting */

int lan_host(lan_lobby *l, uint32_t session, const lan_game *g)
{
    if (sock < 0)
        return -1;
    leave(l);
    memset(l->player, 0, sizeof(l->player));
    while (!session)
        if (getrandom(&session, sizeof(session), GRND_NONBLOCK) != sizeof(session))
            session = (uint32_t)(now() * 1e6);
    l->session = session;
    l->state = LAN_HOSTING;
    l->me = 0;
    l->game = *g;
    l->game_rev = 1 + (int)(now() * 10) % 100000;   /* (new even after a game) */
    t_call = t_say = 0;
    return 0;
}

void lan_change(lan_lobby *l, const lan_game *g)
{
    if (memcmp(&l->game, g, sizeof(*g)) == 0)
        return;
    l->game = *g;
    l->game_rev++;
    for (int i = 1; i < LAN_PLAYERS; i++) {
        l->player[i].ready = 0;
        l->player[i].has = LAN_CHECKING;
    }
    t_say = 0;
}

int lan_can_start(const lan_lobby *l)
{
    int n = 0;
    for (int i = 1; i < LAN_PLAYERS; i++)
        if (l->player[i].here) {
            if (!l->player[i].ready || l->player[i].has != LAN_HAS)
                return 0;
            n++;
        }
    return n > 0;
}

void lan_start(lan_lobby *l)
{
    if (l->state != LAN_HOSTING || !lan_can_start(l))
        return;
    /* the players' numbers: no gaps */
    int n = 1;
    for (int i = 1; i < LAN_PLAYERS; i++)
        if (l->player[i].here) {
            lan_player q = l->player[i];
            memset(&l->player[i], 0, sizeof(l->player[i]));
            q.went = 0;
            l->player[n++] = q;
        }
    l->nplayers = n;
    if (getrandom(&l->match, sizeof(l->match), GRND_NONBLOCK) != sizeof(l->match))
        l->match = l->session + (uint32_t)(now() * 1e3);
    l->state = LAN_STARTING;
    t_start = now();
    t_say = 0;
}

static void say_lobby(lan_lobby *l, int to)
{
    packet p;
    begin(&p, P_LOBBY, l->session);
    put(&p, (uint64_t)to, 1);
    put(&p, (uint64_t)l->game_rev, 4);
    for (int i = 0; i < LAN_PLAYERS; i++) {
        const lan_player *q = &l->player[i];
        put(&p, (uint64_t)q->here, 1);
        if (!q->here)
            continue;
        put_s(&p, q->name);
        put(&p, (uint64_t)(q->smooth | q->has << 1 | q->ready << 3), 1);
    }
    put_game(&p, &l->game);
    send_to(&p, &l->player[to].addr);
}

static void host_hears(lan_lobby *l, packet *p, int type, const struct sockaddr_in *from)
{
    uint32_t id = (uint32_t)get(p, 4);
    int i, free_place = 0;
    for (i = 1; i < LAN_PLAYERS; i++) {
        if (l->player[i].here && l->player[i].id == id)
            break;
        if (!l->player[i].here && !free_place)
            free_place = i;
    }
    lan_player *q = i < LAN_PLAYERS ? &l->player[i] : NULL;
    if (p->bad)
        return;
    if (type == P_LEAVE && q)
        q->here = 0;
    if (type == P_WENT && q)
        q->went = 1;
    if (type != P_JOIN)
        return;
    char name[24], version[40];
    get_s(p, name, sizeof(name));
    get_s(p, version, sizeof(version));
    int f = (int)get(p, 1), rev = (int)get(p, 4);
    if (p->bad)
        return;
    if (!q) {
        packet no;
        if (l->state == LAN_STARTING)
            return;                     /* (it can try again after the game) */
        const char *why = strcmp(version, l->version) ? "THE HOST RUNS ANOTHER VERSION" :
                          !free_place ? "THAT GAME IS FULL" : NULL;
        if (why) {
            begin(&no, P_NO, l->session);
            put_s(&no, why);
            if (strcmp(version, l->version))
                put_s(&no, l->version);
            send_to(&no, from);
            return;
        }
        q = &l->player[free_place];
        memset(q, 0, sizeof(*q));
        q->here = 1;
        q->id = id;
    }
    snprintf(q->name, sizeof(q->name), "%s", name);
    q->addr = *from;
    q->heard = now();
    q->smooth = f & 1;
    /* (what it says of an older game doesn't count) */
    q->has = rev == l->game_rev ? (f >> 1 & 3) : LAN_CHECKING;
    if (q->has > LAN_HASNOT)
        q->has = LAN_CHECKING;
    q->ready = rev == l->game_rev && q->has == LAN_HAS && (f >> 3 & 1);
}

static void host_poll(lan_lobby *l)
{
    double t = now();
    lan_player *h = &l->player[0];
    *h = l->self;
    h->here = 1;
    h->has = LAN_HAS;
    h->ready = 1;
    for (int i = 1; i < LAN_PLAYERS; i++)
        if (l->player[i].here && t - l->player[i].heard > SILENT_S)
            l->player[i].here = 0;

    if (l->state == LAN_STARTING) {
        int waiting = 0;
        for (int i = 1; i < l->nplayers; i++)
            waiting += !l->player[i].went;
        if (!waiting) {
            l->state = LAN_GO;
            return;
        }
        if (t - t_start > START_S) {
            l->state = LAN_HOSTING;     /* back to waiting */
            snprintf(l->why, sizeof(l->why), "SOMEONE DIDN'T ANSWER: TRY AGAIN");
            return;
        }
        if (t - t_say > 0.05) {
            t_say = t;
            for (int i = 1; i < l->nplayers; i++) {
                packet p;
                begin(&p, P_GO, l->session);
                put(&p, (uint64_t)i, 1);
                put(&p, (uint64_t)l->nplayers, 1);
                put(&p, l->match, 4);
                send_to(&p, &l->player[i].addr);
            }
        }
        return;
    }
    if (t - t_call > 1.0) {
        int n = 0;
        packet p;
        t_call = t;
        for (int i = 0; i < LAN_PLAYERS; i++)
            n += l->player[i].here;
        begin(&p, P_CALL, l->session);
        struct sockaddr_in me;
        socklen_t ml = sizeof(me);
        getsockname(sock, (struct sockaddr *)&me, &ml);
        put(&p, ntohs(me.sin_port), 2);
        put_s(&p, l->self.name);
        put_s(&p, l->version);
        put_s(&p, l->game.label);
        put(&p, (uint64_t)l->game.mode, 1);
        put(&p, (uint64_t)n, 1);
        broadcast(&p);
    }
    if (t - t_say > 0.25) {
        t_say = t;
        for (int i = 1; i < LAN_PLAYERS; i++)
            if (l->player[i].here)
                say_lobby(l, i);
    }
}

/* ---------------------------------------------------------------- joining */

void lan_join(lan_lobby *l, uint32_t session, const struct sockaddr_in *at)
{
    leave(l);
    memset(l->player, 0, sizeof(l->player));
    l->session = session;
    l->state = LAN_JOINING;
    l->game_rev = 0;
    l->self.ready = 0;
    l->self.has = LAN_CHECKING;
    l->why[0] = 0;
    memset(&host_at, 0, sizeof(host_at));
    if (at)
        host_at = *at;
    host_heard = now();
    t_say = 0;
}

static void say_join(lan_lobby *l)
{
    packet p;
    begin(&p, P_JOIN, l->session);
    put(&p, my_id, 4);
    put_s(&p, l->self.name);
    put_s(&p, l->version);
    put(&p, (uint64_t)(l->self.smooth | l->self.has << 1 | l->self.ready << 3), 1);
    put(&p, (uint64_t)l->game_rev, 4);
    send_to(&p, &host_at);
}

static void player_hears(lan_lobby *l, packet *p, int type, const struct sockaddr_in *from)
{
    if (from->sin_addr.s_addr != host_at.sin_addr.s_addr || from->sin_port != host_at.sin_port)
        return;
    host_heard = now();
    if (type == P_LEAVE) {
        ended(l, "THE HOST CLOSED THE LOBBY");
    } else if (type == P_NO) {
        char why[64], v[40];
        get_s(p, why, sizeof(why));
        get_s(p, v, sizeof(v));         /* (absent: "") */
        ended(l, why[0] ? why : "THE HOST SAID NO");
        if (v[0])
            fprintf(stderr, "loader: the host runs %s, this is %s\n", v, l->version);
    } else if (type == P_LOBBY) {
        lan_player pl[LAN_PLAYERS];
        lan_game g;
        memset(pl, 0, sizeof(pl));
        int me = (int)get(p, 1), rev = (int)get(p, 4);
        for (int i = 0; i < LAN_PLAYERS; i++) {
            pl[i].here = get(p, 1) != 0;
            if (!pl[i].here)
                continue;
            get_s(p, pl[i].name, sizeof(pl[i].name));
            int f = (int)get(p, 1);
            pl[i].smooth = f & 1;
            pl[i].has = f >> 1 & 3;
            pl[i].ready = f >> 3 & 1;
        }
        if (get_game(p, &g) != 0 || me < 1 || me >= LAN_PLAYERS)
            return;
        if (rev != l->game_rev) {       /* another game: look for its files again */
            l->game_rev = rev;
            l->self.has = LAN_CHECKING;
            l->self.ready = 0;
        }
        l->game = g;
        l->me = me;
        memcpy(l->player, pl, sizeof(pl));
        l->state = LAN_JOINED;
    } else if (type == P_GO && l->state == LAN_JOINED) {
        int me = (int)get(p, 1), n = (int)get(p, 1);
        uint32_t match = (uint32_t)get(p, 4);
        if (p->bad || me < 1 || n > LAN_PLAYERS || me >= n)
            return;
        l->me = me;
        l->nplayers = n;
        l->match = match;
        l->host_addr = host_at.sin_addr;
        l->state = LAN_GO;
    }
}

static void went(lan_lobby *l)
{
    packet p;
    begin(&p, P_WENT, l->session);
    put(&p, my_id, 4);
    send_to(&p, &host_at);
}

static void hear_call(lan_lobby *l, packet *p, uint32_t session, const struct sockaddr_in *from)
{
    lan_found f = { .session = session, .addr = *from, .open = 1, .heard = now() };
    f.addr.sin_port = htons((uint16_t)get(p, 2));
    get_s(p, f.name, sizeof(f.name));
    get_s(p, f.version, sizeof(f.version));
    get_s(p, f.label, sizeof(f.label));
    f.mode = (int)get(p, 1);
    f.players = (int)get(p, 1);
    if (p->bad || f.mode > LAN_ALTDM)
        return;
    /* waiting for this one (back from its game)? */
    if (l->state == LAN_JOINING && session == l->session &&
        (!host_at.sin_port || now() - host_heard > 1)) {
        host_at = f.addr;
        host_heard = now();
        t_say = 0;
    }
    int i = 0;
    while (i < l->nfound && l->found[i].session != session)
        i++;
    if (i == LAN_FOUND)
        return;
    /* A host with two addresses calls from both: its link-local one is best
     * (every Pi has one; a router's address may not have reached us yet),
     * else the one heard first */
#define LINKLOCAL(a) ((ntohl((a).sin_addr.s_addr) >> 16) == 0xa9fe)
    if (i < l->nfound && l->found[i].addr.sin_addr.s_addr != f.addr.sin_addr.s_addr &&
        now() - l->found[i].heard < 3 &&
        (LINKLOCAL(l->found[i].addr) || !LINKLOCAL(f.addr)))
        return;
    l->found[i] = f;
    if (i == l->nfound)
        l->nfound++;
}

void lan_poll(lan_lobby *l)
{
    packet p;
    struct sockaddr_in from;
    int type;
    uint32_t session;

    if (sock < 0)
        return;
    while (receive(ear, &p, &from, &type, &session))
        if (type == P_CALL && l->state != LAN_HOSTING && l->state != LAN_STARTING)
            hear_call(l, &p, session, &from);
    while (receive(sock, &p, &from, &type, &session)) {
        if (session != l->session)
            continue;
        if (l->state == LAN_HOSTING || l->state == LAN_STARTING)
            host_hears(l, &p, type, &from);
        else if (l->state == LAN_JOINING || l->state == LAN_JOINED)
            player_hears(l, &p, type, &from);
        if (l->state == LAN_GO && type == P_GO && host_at.sin_port)
            went(l);                    /* (as often as the host asks) */
    }
    double t = now();
    for (int i = 0; i < l->nfound; i++)
        if (t - l->found[i].heard > SILENT_S)
            l->found[i--] = l->found[--l->nfound];
    if (l->state == LAN_HOSTING || l->state == LAN_STARTING) {
        host_poll(l);
    } else if (l->state == LAN_JOINING || l->state == LAN_JOINED) {
        if (l->state == LAN_JOINED && t - host_heard > SILENT_S) {
            /* gone without a word (or into a game without us): wait for it */
            memset(l->player, 0, sizeof(l->player));
            memset(&host_at, 0, sizeof(host_at));
            l->state = LAN_JOINING;
            l->self.ready = 0;
        }
        if (host_at.sin_port && t - t_say > 0.25) {
            t_say = t;
            say_join(l);
        }
    }
}

int lan_link(void)
{
    if (getenv("RDOOM_LAN_BCAST"))
        return 2;
    DIR *d = opendir("/sys/class/net");
    struct dirent *e;
    int best = 0;
    if (!d)
        return 0;
    while ((e = readdir(d))) {
        char path[300], c = 0;
        if (e->d_name[0] == '.' || strcmp(e->d_name, "lo") == 0 ||
            strncmp(e->d_name, "wl", 2) == 0)
            continue;
        if (best < 1)
            best = 1;
        snprintf(path, sizeof(path), "/sys/class/net/%s/carrier", e->d_name);
        FILE *f = fopen(path, "r");
        if (f && fread(&c, 1, 1, f) == 1 && c == '1')
            best = 2;
        if (f)
            fclose(f);
    }
    closedir(d);
    return best;
}
