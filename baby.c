/* baby.c - the fast brain for the raise-a-bot chess board.
 *
 * The engine knows the rules and how to search. It knows NOTHING about
 * what makes a position good: that comes from the weights the bot learns
 * in Python. With all-zero weights it plays like a baby.
 *
 * Build library: gcc -O2 -shared -fPIC -o libbaby.so baby.c
 * Self-test:     gcc -O2 -DBABY_MAIN -o babytest baby.c && ./babytest
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { EMPTY, PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };
enum { WHITE, BLACK };
enum { F_CAP = 1, F_EP = 2, F_CASTLE = 4, F_DOUBLE = 8 };

/* 0x88 board: square = rank * 16 + file. White pieces > 0, black < 0. */
typedef struct {
    signed char sq[128];
    int side, castle, ep, half, full;
    int king[2];
} Pos;

typedef struct { int m, captured, castle, ep, half; } Undo;

#define MOVE(f, t, pr, fl) ((f) | ((t) << 7) | ((pr) << 14) | ((fl) << 17))
#define FROM(m) ((m) & 127)
#define TO(m) (((m) >> 7) & 127)
#define PROMO(m) (((m) >> 14) & 7)
#define FLAGS(m) ((m) >> 17)
#define OFF(s) ((s) & 0x88)
#define MAXMOVES 256
#define INF 1000000
#define MATE 100000
#define MAXPLY 64

static const int KN[8] = {33, 31, 18, 14, -33, -31, -18, -14};
static const int KG[8] = {17, 16, 15, 1, -1, -15, -16, -17};
static const int DIAG[4] = {17, 15, -15, -17};
static const int ORTH[4] = {16, -16, 1, -1};
static const char *PCS = " pnbrqk";

static int sgn(int side) { return side == WHITE ? 1 : -1; }
static int mine(int pc, int side) { return side == WHITE ? pc > 0 : pc < 0; }
static int theirs(int pc, int side) { return side == WHITE ? pc < 0 : pc > 0; }

static int cmask(int s) {
    switch (s) {
    case 0x00: return 13; case 0x04: return 12; case 0x07: return 14;
    case 0x70: return 7;  case 0x74: return 3;  case 0x77: return 11;
    default: return 15;
    }
}

/* ------------------------------------------------------------ rules */
static int attacked(const Pos *p, int s, int by) {
    int sg = sgn(by), t, i;
    int a = by == WHITE ? s - 15 : s + 15, b = by == WHITE ? s - 17 : s + 17;
    if (!OFF(a) && p->sq[a] == sg * PAWN) return 1;
    if (!OFF(b) && p->sq[b] == sg * PAWN) return 1;
    for (i = 0; i < 8; i++) {
        t = s + KN[i]; if (!OFF(t) && p->sq[t] == sg * KNIGHT) return 1;
        t = s + KG[i]; if (!OFF(t) && p->sq[t] == sg * KING) return 1;
    }
    for (i = 0; i < 4; i++) {
        for (t = s + DIAG[i]; !OFF(t); t += DIAG[i]) {
            int pc = p->sq[t];
            if (pc) { if (pc == sg * BISHOP || pc == sg * QUEEN) return 1; break; }
        }
        for (t = s + ORTH[i]; !OFF(t); t += ORTH[i]) {
            int pc = p->sq[t];
            if (pc) { if (pc == sg * ROOK || pc == sg * QUEEN) return 1; break; }
        }
    }
    return 0;
}

static int in_check(const Pos *p) { return attacked(p, p->king[p->side], p->side ^ 1); }

static void add_steps(const Pos *p, int s, const int *d, int nd, int slide,
                      int *list, int *n, int caps_only) {
    for (int i = 0; i < nd; i++)
        for (int t = s + d[i]; !OFF(t); t += d[i]) {
            int q = p->sq[t];
            if (!q) { if (!caps_only) list[(*n)++] = MOVE(s, t, 0, 0); }
            else { if (theirs(q, p->side)) list[(*n)++] = MOVE(s, t, 0, F_CAP); break; }
            if (!slide) break;
        }
}

static int gen(const Pos *p, int *list, int caps_only) {
    int n = 0, side = p->side, sg = sgn(side);
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int pc = p->sq[s];
        if (!pc || !mine(pc, side)) continue;
        int type = abs(pc);
        if (type == PAWN) {
            int fwd = 16 * sg, start = side == WHITE ? 1 : 6, last = side == WHITE ? 7 : 0;
            int t = s + fwd;
            if (!OFF(t) && !p->sq[t]) {
                if ((t >> 4) == last) {
                    list[n++] = MOVE(s, t, QUEEN, 0);
                    if (!caps_only)
                        for (int pr = ROOK; pr >= KNIGHT; pr--) list[n++] = MOVE(s, t, pr, 0);
                } else if (!caps_only) {
                    list[n++] = MOVE(s, t, 0, 0);
                    if ((s >> 4) == start && !p->sq[t + fwd]) list[n++] = MOVE(s, t + fwd, 0, F_DOUBLE);
                }
            }
            for (int d = -1; d <= 1; d += 2) {
                t = s + fwd + d;
                if (OFF(t)) continue;
                if (p->sq[t] && theirs(p->sq[t], side)) {
                    if ((t >> 4) == last)
                        for (int pr = QUEEN; pr >= KNIGHT; pr--) list[n++] = MOVE(s, t, pr, F_CAP);
                    else list[n++] = MOVE(s, t, 0, F_CAP);
                } else if (t == p->ep) list[n++] = MOVE(s, t, 0, F_CAP | F_EP);
            }
        } else if (type == KNIGHT) add_steps(p, s, KN, 8, 0, list, &n, caps_only);
        else if (type == KING) add_steps(p, s, KG, 8, 0, list, &n, caps_only);
        else {
            if (type != ROOK) add_steps(p, s, DIAG, 4, 1, list, &n, caps_only);
            if (type != BISHOP) add_steps(p, s, ORTH, 4, 1, list, &n, caps_only);
        }
    }
    if (!caps_only) {
        int k = side == WHITE ? 0x04 : 0x74, opp = side ^ 1;
        int ks = side == WHITE ? 1 : 4, qs = side == WHITE ? 2 : 8;
        if (p->sq[k] == sg * KING && !attacked(p, k, opp)) {
            if ((p->castle & ks) && p->sq[k + 3] == sg * ROOK && !p->sq[k + 1] && !p->sq[k + 2]
                && !attacked(p, k + 1, opp) && !attacked(p, k + 2, opp))
                list[n++] = MOVE(k, k + 2, 0, F_CASTLE);
            if ((p->castle & qs) && p->sq[k - 4] == sg * ROOK && !p->sq[k - 1] && !p->sq[k - 2]
                && !p->sq[k - 3] && !attacked(p, k - 1, opp) && !attacked(p, k - 2, opp))
                list[n++] = MOVE(k, k - 2, 0, F_CASTLE);
        }
    }
    return n;
}

static void unmake(Pos *p, const Undo *u) {
    int m = u->m, f = FROM(m), t = TO(m), fl = FLAGS(m);
    p->side ^= 1;
    int side = p->side, pc = PROMO(m) ? sgn(side) * PAWN : p->sq[t];
    p->sq[f] = pc;
    if (fl & F_EP) { p->sq[t] = 0; p->sq[t - 16 * sgn(side)] = u->captured; }
    else p->sq[t] = u->captured;
    if (fl & F_CASTLE) {
        if (t > f) { p->sq[t + 1] = p->sq[t - 1]; p->sq[t - 1] = 0; }
        else { p->sq[t - 2] = p->sq[t + 1]; p->sq[t + 1] = 0; }
    }
    if (abs(pc) == KING) p->king[side] = f;
    p->castle = u->castle; p->ep = u->ep; p->half = u->half;
    if (side == BLACK) p->full--;
}

/* Returns 0 (and leaves the position unchanged) if the move is illegal. */
static int make(Pos *p, int m, Undo *u) {
    int f = FROM(m), t = TO(m), fl = FLAGS(m), pr = PROMO(m), side = p->side;
    int pc = p->sq[f];
    u->m = m; u->captured = p->sq[t]; u->castle = p->castle; u->ep = p->ep; u->half = p->half;
    p->half = (abs(pc) == PAWN || (fl & F_CAP)) ? 0 : p->half + 1;
    p->sq[t] = pr ? sgn(side) * pr : pc;
    p->sq[f] = 0;
    if (fl & F_EP) { int c = t - 16 * sgn(side); u->captured = p->sq[c]; p->sq[c] = 0; }
    if (fl & F_CASTLE) {
        if (t > f) { p->sq[t - 1] = p->sq[t + 1]; p->sq[t + 1] = 0; }
        else { p->sq[t + 1] = p->sq[t - 2]; p->sq[t - 2] = 0; }
    }
    if (abs(pc) == KING) p->king[side] = t;
    p->ep = (fl & F_DOUBLE) ? (f + t) / 2 : -1;
    p->castle &= cmask(f) & cmask(t);
    if (side == BLACK) p->full++;
    p->side ^= 1;
    if (attacked(p, p->king[side], p->side)) { unmake(p, u); return 0; }
    return 1;
}

static int legal_moves(Pos *p, int *out) {
    int list[MAXMOVES], n = gen(p, list, 0), k = 0;
    Undo u;
    for (int i = 0; i < n; i++)
        if (make(p, list[i], &u)) { unmake(p, &u); out[k++] = list[i]; }
    return k;
}

/* ------------------------------------------------------------ FEN / UCI */
static int parse_fen(Pos *p, const char *fen) {
    memset(p, 0, sizeof *p);
    p->ep = -1; p->king[0] = p->king[1] = -1;
    int r = 7, f = 0;
    const char *c = fen;
    for (; *c && *c != ' '; c++) {
        if (*c == '/') { r--; f = 0; continue; }
        if (isdigit((unsigned char)*c)) { f += *c - '0'; continue; }
        const char *x = strchr(PCS + 1, tolower((unsigned char)*c));
        if (!x || r < 0 || f > 7) return 0;
        int type = (int)(x - PCS), s = r * 16 + f, white = isupper((unsigned char)*c);
        p->sq[s] = white ? type : -type;
        if (type == KING) p->king[white ? WHITE : BLACK] = s;
        f++;
    }
    while (*c == ' ') c++;
    p->side = (*c == 'b') ? BLACK : WHITE;
    if (*c) c++;
    while (*c == ' ') c++;
    for (; *c && *c != ' '; c++)
        p->castle |= *c == 'K' ? 1 : *c == 'Q' ? 2 : *c == 'k' ? 4 : *c == 'q' ? 8 : 0;
    while (*c == ' ') c++;
    if (*c >= 'a' && *c <= 'h' && c[1] >= '1' && c[1] <= '8') { p->ep = (c[1] - '1') * 16 + (c[0] - 'a'); c += 2; }
    else if (*c == '-') c++;
    p->half = 0; p->full = 1;
    sscanf(c, "%d %d", &p->half, &p->full);
    return p->king[0] >= 0 && p->king[1] >= 0;
}

static void to_fen(const Pos *p, char *o) {
    for (int r = 7; r >= 0; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            int pc = p->sq[r * 16 + f];
            if (!pc) { empty++; continue; }
            if (empty) { *o++ = (char)('0' + empty); empty = 0; }
            *o++ = pc > 0 ? (char)toupper(PCS[pc]) : PCS[-pc];
        }
        if (empty) *o++ = (char)('0' + empty);
        if (r) *o++ = '/';
    }
    o += sprintf(o, " %c ", p->side == WHITE ? 'w' : 'b');
    if (!p->castle) *o++ = '-';
    if (p->castle & 1) *o++ = 'K';
    if (p->castle & 2) *o++ = 'Q';
    if (p->castle & 4) *o++ = 'k';
    if (p->castle & 8) *o++ = 'q';
    if (p->ep >= 0) o += sprintf(o, " %c%c", 'a' + (p->ep & 7), '1' + (p->ep >> 4));
    else o += sprintf(o, " -");
    sprintf(o, " %d %d", p->half, p->full);
}

static void move_str(int m, char *o) {
    int f = FROM(m), t = TO(m);
    o[0] = (char)('a' + (f & 7)); o[1] = (char)('1' + (f >> 4));
    o[2] = (char)('a' + (t & 7)); o[3] = (char)('1' + (t >> 4));
    if (PROMO(m)) { o[4] = PCS[PROMO(m)]; o[5] = 0; } else o[4] = 0;
}

/* ------------------------------------------------------------ features */
#define NFEAT 22
static const char *FEAT_NAMES[NFEAT] = {
    "pawn", "knight", "bishop", "rook", "queen", "bishop_pair",
    "minor_mobility", "major_mobility", "center_pawns", "center_control",
    "pawn_advance", "passed_pawns", "passed_advance", "doubled_pawns",
    "isolated_pawns", "king_shield", "king_danger", "castled",
    "development", "rook_open_file", "rook_seventh", "tempo"};

static int mobility(const Pos *p, int s, const int *d, int nd, int slide, int side) {
    int m = 0;
    for (int i = 0; i < nd; i++)
        for (int t = s + d[i]; !OFF(t); t += d[i]) {
            int q = p->sq[t];
            if (!q || !mine(q, side)) m++;
            if (q || !slide) break;
        }
    return m;
}

/* Features from WHITE's point of view (white value minus black value). */
static void features(const Pos *p, double *f) {
    double v[2][NFEAT];
    int cnt[2][8], minr[2][8], maxr[2][8];
    memset(v, 0, sizeof v);
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < 8; i++) { cnt[c][i] = 0; minr[c][i] = 8; maxr[c][i] = -1; }
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        if (abs(p->sq[s]) != PAWN) continue;
        int c = p->sq[s] > 0 ? WHITE : BLACK, fl = s & 7, r = s >> 4;
        cnt[c][fl]++;
        if (r < minr[c][fl]) minr[c][fl] = r;
        if (r > maxr[c][fl]) maxr[c][fl] = r;
    }
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int pc = p->sq[s];
        if (!pc) continue;
        int c = pc > 0 ? WHITE : BLACK, type = abs(pc), r = s >> 4, fl = s & 7;
        int rel = c == WHITE ? r : 7 - r;
        double *x = v[c];
        switch (type) {
        case PAWN: {
            x[0] += 1;
            x[10] += (rel - 1) / 8.0;
            if ((fl == 3 || fl == 4) && (r == 3 || r == 4)) x[8] += 1;
            int passed = 1;
            for (int ff = fl - 1; ff <= fl + 1; ff++) {
                if (ff < 0 || ff > 7) continue;
                if (c == WHITE && maxr[BLACK][ff] > r) passed = 0;
                if (c == BLACK && minr[WHITE][ff] < r) passed = 0;
            }
            if (passed) { x[11] += 1; x[12] += rel * rel / 36.0; }
            break;
        }
        case KNIGHT:
            x[1] += 1; x[6] += mobility(p, s, KN, 8, 0, c) / 10.0;
            if (rel) x[18] += 1;
            break;
        case BISHOP:
            x[2] += 1; x[6] += mobility(p, s, DIAG, 4, 1, c) / 10.0;
            if (rel) x[18] += 1;
            break;
        case ROOK:
            x[3] += 1; x[7] += mobility(p, s, ORTH, 4, 1, c) / 10.0;
            if (!cnt[c][fl]) x[19] += 1;
            if (rel == 6) x[20] += 1;
            break;
        case QUEEN:
            x[4] += 1;
            x[7] += (mobility(p, s, ORTH, 4, 1, c) + mobility(p, s, DIAG, 4, 1, c)) / 10.0;
            break;
        }
    }
    static const int center[4] = {0x33, 0x34, 0x43, 0x44};
    for (int c = 0; c < 2; c++) {
        double *x = v[c];
        int sg = sgn(c), k = p->king[c], krel = c == WHITE ? (k >> 4) : 7 - (k >> 4), kf = k & 7;
        if (x[2] >= 2) x[5] = 1;
        for (int fl = 0; fl < 8; fl++) {
            if (cnt[c][fl] > 1) x[13] += cnt[c][fl] - 1;
            int left = fl > 0 ? cnt[c][fl - 1] : 0, right = fl < 7 ? cnt[c][fl + 1] : 0;
            if (cnt[c][fl] && !left && !right) x[14] += cnt[c][fl];
        }
        for (int i = 0; i < 4; i++) if (attacked(p, center[i], c)) x[9] += 1;
        if (krel <= 1)
            for (int d = 15; d <= 17; d++) {
                int t = k + sg * d;
                if (!OFF(t) && p->sq[t] == sg * PAWN) x[15] += 1;
            }
        if (attacked(p, k, c ^ 1)) x[16] += 1;
        for (int i = 0; i < 8; i++) {
            int t = k + KG[i];
            if (!OFF(t) && attacked(p, t, c ^ 1)) x[16] += 1;
        }
        if (krel == 0 && (kf >= 6 || kf <= 2)) x[17] = 1;
    }
    for (int i = 0; i < NFEAT; i++) f[i] = v[WHITE][i] - v[BLACK][i];
    f[21] = p->side == WHITE ? 1 : -1;
}

/* ------------------------------------------------------------ search */
static const double *W;
static long long nodes;
static clock_t deadline;
static int stopped;
static const int VAL[7] = {0, 1, 3, 3, 5, 9, 20};

static int evaluate(const Pos *p) {
    double f[NFEAT], s = 0;
    features(p, f);
    for (int i = 0; i < NFEAT; i++) s += W[i] * f[i];
    double cp = s * 100;
    if (cp > 50000) cp = 50000;
    if (cp < -50000) cp = -50000;
    return p->side == WHITE ? (int)cp : -(int)cp;
}

static int time_up(void) {
    if ((++nodes & 2047) == 0 && deadline && clock() > deadline) stopped = 1;
    return stopped;
}

static void score_moves(const Pos *p, const int *list, int *sc, int n) {
    for (int i = 0; i < n; i++) {
        int m = list[i], s = 0;
        if (FLAGS(m) & F_CAP) {
            int victim = (FLAGS(m) & F_EP) ? PAWN : abs(p->sq[TO(m)]);
            s = 1000 + 10 * VAL[victim] - VAL[abs(p->sq[FROM(m)])];
        }
        if (PROMO(m)) s += 900 + PROMO(m);
        sc[i] = s;
    }
}

static int pick(int *list, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    int tm = list[i], ts = sc[i];
    list[i] = list[b]; sc[i] = sc[b]; list[b] = tm; sc[b] = ts;
    return list[i];
}

static int qsearch(Pos *p, int alpha, int beta, int ply) {
    if (time_up()) return 0;
    int stand = evaluate(p);
    if (stand >= beta || ply >= MAXPLY) return stand;
    if (stand > alpha) alpha = stand;
    int list[MAXMOVES], sc[MAXMOVES], n = gen(p, list, 1);
    Undo u;
    score_moves(p, list, sc, n);
    for (int i = 0; i < n; i++) {
        int m = pick(list, sc, n, i);
        if (!make(p, m, &u)) continue;
        int v = -qsearch(p, -beta, -alpha, ply + 1);
        unmake(p, &u);
        if (stopped) return 0;
        if (v >= beta) return v;
        if (v > alpha) alpha = v;
    }
    return alpha;
}

static int search(Pos *p, int depth, int alpha, int beta, int ply) {
    if (time_up()) return 0;
    if (p->half >= 100) return 0;
    if (ply >= MAXPLY) return evaluate(p);
    int check = in_check(p);
    if (check) depth++;
    if (depth <= 0) return qsearch(p, alpha, beta, ply);
    int list[MAXMOVES], sc[MAXMOVES], n = gen(p, list, 0), legal = 0, best = -INF;
    Undo u;
    score_moves(p, list, sc, n);
    for (int i = 0; i < n; i++) {
        int m = pick(list, sc, n, i);
        if (!make(p, m, &u)) continue;
        legal++;
        int v = -search(p, depth - 1, -beta, -alpha, ply + 1);
        unmake(p, &u);
        if (stopped) return 0;
        if (v > best) best = v;
        if (v > alpha) alpha = v;
        if (alpha >= beta) break;
    }
    if (!legal) return check ? -MATE + ply : 0;
    return best;
}

/* ------------------------------------------------------------ public API */
int baby_nfeatures(void) { return NFEAT; }
const char *baby_feature_name(int i) { return (i >= 0 && i < NFEAT) ? FEAT_NAMES[i] : ""; }

int baby_features(const char *fen, double *out) {
    Pos p;
    if (!parse_fen(&p, fen)) return 0;
    features(&p, out);
    return NFEAT;
}

int baby_legal(const char *fen, char *out, int outlen) {
    Pos p;
    int moves[MAXMOVES], n, used = 0;
    out[0] = 0;
    if (!parse_fen(&p, fen)) return -1;
    n = legal_moves(&p, moves);
    for (int i = 0; i < n && used + 7 < outlen; i++) {
        char s[6];
        move_str(moves[i], s);
        used += sprintf(out + used, i ? " %s" : "%s", s);
    }
    return n;
}

/* Returns 0 illegal, 1 quiet move, 2 capture or promotion. Missing promo letter = queen. */
int baby_after(const char *fen, const char *uci, char *out_fen) {
    Pos p;
    int moves[MAXMOVES], n;
    Undo u;
    if (!parse_fen(&p, fen) || strlen(uci) < 4) return 0;
    n = legal_moves(&p, moves);
    for (int i = 0; i < n; i++) {
        char s[6];
        move_str(moves[i], s);
        if (strncmp(s, uci, 4)) continue;
        if (PROMO(moves[i]) && !(uci[4] == s[4] || (!uci[4] && PROMO(moves[i]) == QUEEN))) continue;
        int noisy = (FLAGS(moves[i]) & F_CAP) || PROMO(moves[i]);
        make(&p, moves[i], &u);
        to_fen(&p, out_fen);
        return noisy ? 2 : 1;
    }
    return 0;
}

/* 0 playing, 1 checkmate (side to move lost), 2 stalemate,
   3 insufficient material, 4 fifty-move rule, -1 bad FEN */
int baby_status(const char *fen) {
    Pos p;
    int moves[MAXMOVES], minors = 0, heavy = 0;
    if (!parse_fen(&p, fen)) return -1;
    if (!legal_moves(&p, moves)) return in_check(&p) ? 1 : 2;
    if (p.half >= 100) return 4;
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int t = abs(p.sq[s]);
        if (t == KNIGHT || t == BISHOP) minors++;
        else if (t == PAWN || t == ROOK || t == QUEEN) heavy++;
    }
    return (!heavy && minors <= 1) ? 3 : 0;
}

/* Search with the given weights. Writes root moves (best first) as
   space-separated UCI into out_moves and their scores (centipawns, side to
   move) into out_scores. all_scores=1 gives useful scores for every move
   (needed for handicapped play); 0 only guarantees the best move. */
int baby_search(const char *fen, const double *w, int max_depth, int time_ms,
                int all_scores, char *out_moves, int *out_scores, int max_out) {
    Pos p;
    int moves[MAXMOVES], scores[MAXMOVES], tmp[MAXMOVES] = {0}, n;
    Undo u;
    out_moves[0] = 0;
    if (!parse_fen(&p, fen)) return -1;
    n = legal_moves(&p, moves);
    if (n <= 0) return 0;
    W = w; nodes = 0; stopped = 0;
    if (max_depth < 1) max_depth = 1;
    if (max_depth > MAXPLY - 4) max_depth = MAXPLY - 4;
    clock_t limit = time_ms > 0 ? clock() + (clock_t)((double)time_ms * CLOCKS_PER_SEC / 1000) : 0;
    for (int i = 0; i < n; i++) scores[i] = 0;
    for (int d = 1; d <= max_depth; d++) {
        deadline = d == 1 ? 0 : limit;          /* depth 1 always finishes */
        int best = -INF;
        for (int i = 0; i < n; i++) {
            int floor = best == -INF ? -INF : (all_scores ? best - 300 : best);
            make(&p, moves[i], &u);
            int v = -search(&p, d - 1, -INF, -floor, 1);
            unmake(&p, &u);
            if (stopped) break;
            tmp[i] = v;
            if (v > best) best = v;
        }
        if (stopped) break;
        for (int i = 1; i < n; i++) {           /* sort best first */
            int m = moves[i], s = tmp[i], j = i - 1;
            while (j >= 0 && tmp[j] < s) { moves[j + 1] = moves[j]; tmp[j + 1] = tmp[j]; j--; }
            moves[j + 1] = m; tmp[j + 1] = s;
        }
        memcpy(scores, tmp, sizeof(int) * (size_t)n);
        if (best >= MATE - MAXPLY) break;       /* found a forced mate */
    }
    int used = 0, k = n < max_out ? n : max_out;
    for (int i = 0; i < k; i++) {
        char s[6];
        move_str(moves[i], s);
        used += sprintf(out_moves + used, i ? " %s" : "%s", s);
        out_scores[i] = scores[i];
    }
    return k;
}

static long long perft(Pos *p, int d) {
    if (!d) return 1;
    int list[MAXMOVES], n = gen(p, list, 0);
    long long total = 0;
    Undo u;
    for (int i = 0; i < n; i++)
        if (make(p, list[i], &u)) { total += perft(p, d - 1); unmake(p, &u); }
    return total;
}

long long baby_perft(const char *fen, int depth) {
    Pos p;
    if (!parse_fen(&p, fen)) return -1;
    return perft(&p, depth);
}

#ifdef BABY_MAIN
/* Checks move generation against known-correct perft counts. */
int main(void) {
    struct { const char *fen; int depth; long long want; } t[] = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603},
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624},
        {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333},
        {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487},
    };
    int fails = 0;
    for (int i = 0; i < 5; i++) {
        long long got = baby_perft(t[i].fen, t[i].depth);
        printf("perft %d: %lld (want %lld) %s\n", i + 1, got, t[i].want, got == t[i].want ? "ok" : "FAIL");
        fails += got != t[i].want;
    }
    return fails;
}
#endif
