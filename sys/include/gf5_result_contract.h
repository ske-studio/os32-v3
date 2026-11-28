#ifndef GF5_RESULT_CONTRACT_H
#define GF5_RESULT_CONTRACT_H
enum gf5_rc {
    GF5_OK=0, GF5_EINVAL=-501, GF5_ENOTSUP=-502, GF5_EBIOS=-503,
    GF5_ERANGE=-504, GF5_EBUSY=-505, GF5_ETIME=-506, GF5_EIO=-507,
    GF5_ENOMEM=-508, GF5_ESTATE=-509,
    GF5_ENODEV=-510 /* Decoded table/wiring confirms component absence only. */
};
#endif
