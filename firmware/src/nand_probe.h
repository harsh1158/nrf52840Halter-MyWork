/* Read-only SPI NAND identification for bench bring-up (WBS 4.1 step 1). */
#ifndef HALTER_NAND_PROBE_H
#define HALTER_NAND_PROBE_H

/* Logs the probe results; returns 0 if the part and geometry match expectations. */
int halter_nand_probe(void);

#endif
