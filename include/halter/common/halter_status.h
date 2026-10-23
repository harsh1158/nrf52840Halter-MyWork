/*
 * HALTER portable status codes.
 *
 * Every public API returns one of these. Uncertain storage or authorization
 * state is never reported as HALTER_OK.
 */
#ifndef HALTER_STATUS_H
#define HALTER_STATUS_H

typedef enum {
    HALTER_OK = 0,
    HALTER_ERR_ARG,          /* invalid argument or NULL pointer */
    HALTER_ERR_LENGTH,       /* buffer too short or length field out of range */
    HALTER_ERR_FORMAT,       /* magic, version, type or reserved field invalid */
    HALTER_ERR_CRC,          /* CRC mismatch */
    HALTER_ERR_SIGNATURE,    /* commit signature or sequence echo mismatch */
    HALTER_ERR_UNSUPPORTED,  /* valid but unsupported value (e.g. encoding) */
    HALTER_ERR_STATE,        /* operation not allowed in current state */
    HALTER_ERR_UNCERTAIN,    /* outcome unknown; caller must not assume success */
    HALTER_ERR_ERASED,       /* storage page is blank (all 0xFF); not data */
    HALTER_ERR_IO,           /* device reported failure (e.g. NAND P_FAIL/E_FAIL) */
    HALTER_ERR_FULL          /* no capacity left for this write; caller performs safe stop */
} halter_status_t;

#endif /* HALTER_STATUS_H */
