/*
 * dice.c - 3D d20 geometry and dice physics for LifeTracker 3DS.
 */
#include "dice.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f

static float IV[12][3];
static int   IF[20][3];
static float FC[20][3], FN[20][3], FU[20][3], FR[20][3];
static int   FNUM[20];
static float LV[3];

/* ---------- small 3x3 matrix helpers (row-major) ---------- */
static void cross3(const float *a, const float *b, float *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
static float len3(const float *a) { return sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

static void mmul(const float *A, const float *B, float *O)
{
    float T[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            T[i * 3 + j] = A[i * 3] * B[j] + A[i * 3 + 1] * B[3 + j] + A[i * 3 + 2] * B[6 + j];
    memcpy(O, T, sizeof T);
}
static void mapp(const float *M, const float *v, float *o)
{
    float t[3];
    for (int i = 0; i < 3; i++) t[i] = M[i * 3] * v[0] + M[i * 3 + 1] * v[1] + M[i * 3 + 2] * v[2];
    memcpy(o, t, sizeof t);
}
static void mtrans(const float *A, float *O)
{
    float T[9];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) T[i * 3 + j] = A[j * 3 + i];
    memcpy(O, T, sizeof T);
}
static void ident(float *O) { static const float I[9] = {1,0,0, 0,1,0, 0,0,1}; memcpy(O, I, sizeof I); }
static void rotA(const float *ax, float t, float *O)
{
    float x = ax[0], y = ax[1], z = ax[2], c = cosf(t), s = sinf(t), k = 1 - c;
    O[0] = c + x * x * k;     O[1] = x * y * k - z * s; O[2] = x * z * k + y * s;
    O[3] = y * x * k + z * s; O[4] = c + y * y * k;     O[5] = y * z * k - x * s;
    O[6] = z * x * k - y * s; O[7] = z * y * k + x * s; O[8] = c + z * z * k;
}
static float frand(void) { return (float)rand() / (float)RAND_MAX; }

/* ---------- geometry ---------- */
void dice_init(void)
{
    const float P = (1.0f + sqrtf(5.0f)) / 2.0f;
    const float v[12][3] = {
        {-1, P, 0}, {1, P, 0}, {-1, -P, 0}, {1, -P, 0}, {0, -1, P}, {0, 1, P},
        {0, -1, -P}, {0, 1, -P}, {P, 0, -1}, {P, 0, 1}, {-P, 0, -1}, {-P, 0, 1},
    };
    memcpy(IV, v, sizeof IV);

    int nf = 0;
    for (int a = 0; a < 12; a++)
        for (int b = a + 1; b < 12; b++)
            for (int c = b + 1; c < 12; c++) {
                float d1[3], d2[3], d3[3];
                for (int k = 0; k < 3; k++) { d1[k] = IV[a][k] - IV[b][k]; d2[k] = IV[b][k] - IV[c][k]; d3[k] = IV[a][k] - IV[c][k]; }
                if (fabsf(len3(d1) - 2) < 0.01f && fabsf(len3(d2) - 2) < 0.01f && fabsf(len3(d3) - 2) < 0.01f && nf < 20) {
                    IF[nf][0] = a; IF[nf][1] = b; IF[nf][2] = c; nf++;
                }
            }

    for (int f = 0; f < 20; f++) {
        for (int k = 0; k < 3; k++) FC[f][k] = (IV[IF[f][0]][k] + IV[IF[f][1]][k] + IV[IF[f][2]][k]) / 3.0f;
        float l = len3(FC[f]);
        for (int k = 0; k < 3; k++) FN[f][k] = FC[f][k] / l;
        float up[3];
        for (int k = 0; k < 3; k++) up[k] = IV[IF[f][0]][k] - FC[f][k];
        float ul = len3(up);
        for (int k = 0; k < 3; k++) FU[f][k] = up[k] / ul;
        cross3(FN[f], FU[f], FR[f]);
    }

    /* opposite faces add up to 21, like a real d20 */
    memset(FNUM, 0, sizeof FNUM);
    int next = 1;
    for (int i = 0; i < 20; i++) {
        if (FNUM[i]) continue;
        for (int o = 0; o < 20; o++) {
            float s[3] = { FN[o][0] + FN[i][0], FN[o][1] + FN[i][1], FN[o][2] + FN[i][2] };
            if (len3(s) < 1e-4f) { FNUM[i] = next; FNUM[o] = 21 - next; next++; break; }
        }
    }

    float l[3] = { -0.45f, -0.6f, 0.66f }, ll = len3(l);
    for (int k = 0; k < 3; k++) LV[k] = l[k] / ll;
}

int dice_face_number(int face) { return FNUM[face]; }

void dice_end_matrix(int num, float out[9])
{
    int fi = 0;
    for (int i = 0; i < 20; i++) if (FNUM[i] == num) fi = i;
    float z[3] = {0, 0, 1}, ax[3], A[9];
    cross3(FN[fi], z, ax);
    float al = len3(ax);
    if (al < 1e-6f) {
        if (FN[fi][2] > 0) ident(A);
        else { float x[3] = {1, 0, 0}; rotA(x, PI_F, A); }
    } else {
        for (int k = 0; k < 3; k++) ax[k] /= al;
        float c = FN[fi][2]; if (c > 1) c = 1; if (c < -1) c = -1;
        rotA(ax, acosf(c), A);
    }
    float u[3], Rz[9];
    mapp(A, FU[fi], u);
    rotA(z, -PI_F / 2 - atan2f(u[1], u[0]), Rz);
    mmul(Rz, A, A);
    float xa[3] = {1, 0, 0}, ya[3] = {0, 1, 0}, Tx[9], Ty[9], T[9];
    rotA(xa, 0.3f, Tx);
    rotA(ya, -0.26f, Ty);
    mmul(Tx, Ty, T);
    mmul(T, A, out);
}

int dice_front_number(const float M[9])
{
    float best = -2; int bi = 0;
    for (int f = 0; f < 20; f++) {
        float n[3]; mapp(M, FN[f], n);
        if (n[2] > best) { best = n[2]; bi = f; }
    }
    return FNUM[bi];
}

void dice_matrix_at(const Die *d, int step, float out[9])
{
    if (step < 0) step = 0;
    if (step > d->nsteps - 1) step = d->nsteps - 1;
    mmul(d->path[step].R, d->M0, out);
}

int dice_faces(const float M[9], DieFace out[20], int *front)
{
    float P[12][3];
    for (int i = 0; i < 12; i++) mapp(M, IV[i], P[i]);
    int n = 0;
    for (int f = 0; f < 20; f++) {
        float nn[3]; mapp(M, FN[f], nn);
        if (nn[2] <= 0) continue;
        DieFace *o = &out[n++];
        float c[3], u[3], r[3];
        mapp(M, FC[f], c); mapp(M, FU[f], u); mapp(M, FR[f], r);
        for (int k = 0; k < 3; k++) { o->x[k] = P[IF[f][k]][0]; o->y[k] = P[IF[f][k]][1]; }
        o->cx = c[0]; o->cy = c[1]; o->depth = c[2]; o->nz = nn[2];
        float b = nn[0] * LV[0] + nn[1] * LV[1] + nn[2] * LV[2];
        o->bright = b > 0 ? b : 0;
        o->ux = u[0]; o->uy = u[1]; o->rx = r[0]; o->ry = r[1];
        o->num = FNUM[f];
    }
    /* back to front */
    for (int i = 1; i < n; i++) {
        DieFace t = out[i]; int j = i - 1;
        while (j >= 0 && out[j].depth > t.depth) { out[j + 1] = out[j]; j--; }
        out[j + 1] = t;
    }
    int fi = 0;
    for (int i = 1; i < n; i++) if (out[i].nz > out[fi].nz) fi = i;
    if (front) *front = fi;
    return n;
}

/* ---------- physics ---------- */
typedef struct { bool has, mv; float x, y, vx, vy, hz, vz, R[9]; } Body;

static void add_event(Die *d, int step, float vol)
{
    if (d->nev < DIE_MAX_EVENTS) { d->ev[d->nev].step = step; d->ev[d->nev].vol = vol > 1 ? 1 : vol; d->nev++; }
}

void dice_sim(Die *dice, int n, const bool *roll, const float *sx, const float *sy)
{
    const float dt = 1.0f / DIE_STEP_HZ, pad = DIE_RADIUS, DR = DIE_RADIUS;
    const float BX = TABLE_BX, BY = TABLE_BY;
    Body b[DIE_MAX_PLAYERS];
    memset(b, 0, sizeof b);

    for (int i = 0; i < n; i++) {
        Die *d = &dice[i];
        if (roll[i]) {
            float a = frand() * 2 * PI_F, sp = 500 + frand() * 250;
            b[i].has = b[i].mv = true;
            b[i].x = sx[i] + (frand() - 0.5f) * 20;
            b[i].y = sy[i] + (frand() - 0.5f) * 20;
            b[i].vx = cosf(a) * sp;
            b[i].vy = sinf(a) * sp - 120;
            b[i].hz = 8; b[i].vz = 120 + frand() * 60;
            ident(b[i].R);
            d->active = true; d->out = false; d->final = 1 + rand() % 20;
            d->nsteps = 0; d->nev = 0; d->lastStep = -1;
        } else if (d->active && d->nsteps > 0) {
            b[i].has = true; b[i].mv = false;
            b[i].x = d->path[d->nsteps - 1].x; b[i].y = d->path[d->nsteps - 1].y;
            d->out = true;
        }
    }

    for (int k = 0; k < DIE_MAX_STEPS; k++) {
        for (int i = 0; i < n; i++) if (b[i].mv) {
            DieStep *s = &dice[i].path[k];
            s->x = b[i].x; s->y = b[i].y; s->hz = b[i].hz; memcpy(s->R, b[i].R, sizeof s->R);
            dice[i].nsteps = k + 1;
        }
        bool moving = false;
        for (int i = 0; i < n; i++) if (b[i].mv) {
            Body *q = &b[i];
            float oy = q->y, ox = q->x;
            q->x += q->vx * dt; q->y += q->vy * dt;
            bool hit = false;
            if (q->x < pad)        { q->x = 2 * pad - q->x;          q->vx = -q->vx * 0.7f; hit = true; }
            if (q->x > 400 - pad)  { q->x = 2 * (400 - pad) - q->x;  q->vx = -q->vx * 0.7f; hit = true; }
            if (q->y < pad)        { q->y = 2 * pad - q->y;          q->vy = -q->vy * 0.7f; hit = true; }
            if (q->y > 480 - pad)  { q->y = 2 * (480 - pad) - q->y;  q->vy = -q->vy * 0.7f; hit = true; }
            if (q->y > BY - pad && (q->x < BX + pad || q->x > BX + 320 - pad)) {   /* ledges */
                if (oy <= BY - pad) { q->y = 2 * (BY - pad) - q->y; q->vy = -fabsf(q->vy) * 0.7f; }
                else { q->x = q->x < BX + pad ? 2 * (BX + pad) - q->x : 2 * (BX + 320 - pad) - q->x; q->vx = -q->vx * 0.7f; }
                hit = true;
            }
            if (hit) {
                add_event(&dice[i], k, sqrtf(q->vx * q->vx + q->vy * q->vy) / 450);
                float t = (frand() - 0.5f) * 0.4f, c = cosf(t), s = sinf(t);
                float nvx = q->vx * c - q->vy * s, nvy = q->vx * s + q->vy * c;
                q->vx = nvx; q->vy = nvy;
                if (q->hz < 2 && q->vz < 35) q->vz = 35;
            }
            float mx = q->x - ox, my = q->y - oy, dd = sqrtf(mx * mx + my * my);
            if (dd > 1e-6f) {
                float ax[3] = { -my / dd, mx / dd, 0 }, Rs[9];
                rotA(ax, dd / DR * 0.85f, Rs);
                mmul(Rs, q->R, q->R);
            }
            q->hz += q->vz * dt; q->vz -= 700 * dt;
            if (q->hz < 0) {
                q->hz = 0;
                if (q->vz < -25) add_event(&dice[i], k, -q->vz / 170 * 0.8f);
                q->vz = -q->vz * 0.42f;
                if (q->vz < 18) q->vz = 0;
            }
            float s0 = sqrtf(q->vx * q->vx + q->vy * q->vy);
            float s1 = s0 * expf(-1.0f * dt) - (q->hz > 0 ? 15 : 85) * dt;
            if (s1 < 0) s1 = 0;
            if (s0 > 0) { q->vx *= s1 / s0; q->vy *= s1 / s0; }
            if (s1 > 3 || q->hz > 0 || q->vz > 0) moving = true;
        }
        /* dice knocking into each other */
        for (int u = 0; u < n; u++) for (int v = u + 1; v < n; v++) {
            Body *A = &b[u], *B = &b[v];
            if (!A->has || !B->has || (!A->mv && !B->mv)) continue;
            float dx = B->x - A->x, dy = B->y - A->y, dist = sqrtf(dx * dx + dy * dy);
            if (dist >= 2 * DR || dist < 1e-6f) continue;
            float nx = dx / dist, ny = dy / dist, ov = 2 * DR - dist;
            if (A->mv && B->mv) {
                A->x -= nx * ov / 2; A->y -= ny * ov / 2; B->x += nx * ov / 2; B->y += ny * ov / 2;
                float rv = (B->vx - A->vx) * nx + (B->vy - A->vy) * ny;
                if (rv < 0) {
                    float j = -1.85f * rv / 2;
                    A->vx -= j * nx; A->vy -= j * ny; B->vx += j * nx; B->vy += j * ny;
                    add_event(&dice[u], k, -rv / 400);
                }
            } else {
                Body *Pm = A->mv ? A : B;
                Die *pd = A->mv ? &dice[u] : &dice[v];
                float sg = A->mv ? -1.0f : 1.0f;
                Pm->x += sg * nx * ov; Pm->y += sg * ny * ov;
                float vn = Pm->vx * nx + Pm->vy * ny;
                if (vn * sg < 0) {
                    Pm->vx -= 1.75f * vn * nx; Pm->vy -= 1.75f * vn * ny;
                    add_event(pd, k, fabsf(vn) / 400);
                }
            }
        }
        if (!moving && k > 100) break;
    }

    for (int i = 0; i < n; i++) if (b[i].mv) {
        Die *d = &dice[i];
        DieStep *s = &d->path[d->nsteps];
        s->x = b[i].x; s->y = b[i].y; s->hz = 0; memcpy(s->R, b[i].R, sizeof s->R);
        d->nsteps++;
        float Rt[9], E[9];
        mtrans(b[i].R, Rt);
        dice_end_matrix(d->final, E);
        mmul(Rt, E, d->M0);
    }
}
