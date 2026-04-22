#include "buddy.h"
#include <stdlib.h>
#include <stdint.h>
#define NULL ((void *)0)

#define MAXRANK_CONST 16
#define PAGE_SIZE 4096

static uint8_t **freebits;
static int *freecnt;
static int size_pages[MAXRANK_CONST + 1];
static int nb[MAXRANK_CONST + 1];
static int *alloc_rank_map; // by base page index
static void *base;
static int npages;

static int valid_rank(int r) { return r >= 1 && r <= MAXRANK_CONST; }

static int page_index_of(void *p) {
    if (p == NULL || base == NULL) return -1;
    intptr_t off = (intptr_t)((uint8_t *)p - (uint8_t *)base);
    if (off < 0) return -1;
    if (off % PAGE_SIZE != 0) return -1;
    int idx = off / PAGE_SIZE;
    if (idx < 0 || idx >= npages) return -1;
    return idx;
}

int init_page(void *p, int pgcount){
    base = p; npages = pgcount;
    if (p == NULL || pgcount <= 0) return -EINVAL;

    for (int r = 1; r <= MAXRANK_CONST; ++r) size_pages[r] = 1 << (r - 1);
    for (int r = 1; r <= MAXRANK_CONST; ++r) nb[r] = npages / size_pages[r];

    freebits = (uint8_t **)malloc((MAXRANK_CONST + 1) * sizeof(uint8_t *));
    freecnt = (int *)malloc((MAXRANK_CONST + 1) * sizeof(int));
    if (!freebits || !freecnt) return -EINVAL;

    for (int r = 1; r <= MAXRANK_CONST; ++r) {
        freebits[r] = (uint8_t *)malloc(nb[r] * sizeof(uint8_t));
        if (!freebits[r]) return -EINVAL;
        for (int i = 0; i < nb[r]; ++i) freebits[r][i] = 0;
        freecnt[r] = 0;
    }

    alloc_rank_map = (int *)malloc(npages * sizeof(int));
    if (!alloc_rank_map) return -EINVAL;
    for (int i = 0; i < npages; ++i) alloc_rank_map[i] = 0;

    if (nb[MAXRANK_CONST] >= 1 && npages % size_pages[MAXRANK_CONST] == 0) {
        freebits[MAXRANK_CONST][0] = 1;
        freecnt[MAXRANK_CONST] = 1;
    } else {
        int remaining = npages;
        int offset_pages = 0;
        for (int r = MAXRANK_CONST; r >= 1; --r) {
            int sp = size_pages[r];
            while (remaining >= sp) {
                int i = offset_pages / sp;
                freebits[r][i] = 1;
                freecnt[r]++;
                offset_pages += sp;
                remaining -= sp;
            }
        }
    }
    return OK;
}

void *alloc_pages(int rank){
    if (!valid_rank(rank)) return ERR_PTR(-EINVAL);
    for (int k = rank; k <= MAXRANK_CONST; ++k) {
        for (int i = 0; i < nb[k]; ++i) {
            if (freebits[k][i]) {
                int curk = k, curi = i;
                while (curk > rank) {
                    freebits[curk][curi] = 0; freecnt[curk]--;
                    int child = curi * 2;
                    freebits[curk - 1][child] = 1; freecnt[curk - 1]++;
                    freebits[curk - 1][child + 1] = 1; freecnt[curk - 1]++;
                    curk -= 1; curi = child; // go left
                }
                if (!freebits[curk][curi]) {
                    // It may have been set to 0 by previous step only when curk==rank after last split
                } else {
                    freebits[curk][curi] = 0; freecnt[curk]--;
                }
                int page_idx = curi * size_pages[curk];
                alloc_rank_map[page_idx] = rank;
                return (uint8_t *)base + (intptr_t)page_idx * PAGE_SIZE;
            }
        }
    }
    return ERR_PTR(-ENOSPC);
}

int return_pages(void *p){
    int pi = page_index_of(p);
    if (pi < 0) return -EINVAL;
    int r = alloc_rank_map[pi];
    if (r <= 0 || !valid_rank(r)) return -EINVAL;
    alloc_rank_map[pi] = 0;
    int i = pi / size_pages[r];
    freebits[r][i] = 1; freecnt[r]++;
    while (r < MAXRANK_CONST) {
        int j = i ^ 1;
        if (j < 0 || j >= nb[r] || !freebits[r][j]) break;
        freebits[r][i] = 0; freebits[r][j] = 0; freecnt[r] -= 2;
        i >>= 1; r++;
        freebits[r][i] = 1; freecnt[r]++;
    }
    return OK;
}

int query_ranks(void *p){
    int pi = page_index_of(p);
    if (pi < 0) return -EINVAL;
    if (alloc_rank_map[pi] > 0) return alloc_rank_map[pi];
    for (int r = MAXRANK_CONST; r >= 1; --r) {
        int i = pi / size_pages[r];
        if (i >= 0 && i < nb[r] && freebits[r][i]) return r;
    }
    return -EINVAL;
}

int query_page_counts(int rank){
    if (!valid_rank(rank)) return -EINVAL;
    return freecnt[rank];
}
