#ifndef BWCE_MODEL_H
#define BWCE_MODEL_H
struct bwce_model {
    unsigned id, address, dbc, flags, locked, bad;
    unsigned root_selects, roots, selects, reads, writes;
    unsigned tick, route_on, route_off, drop, restore, first_transfer;
    unsigned probe[7], starts;
};
extern struct bwce_model bridge;
#endif
