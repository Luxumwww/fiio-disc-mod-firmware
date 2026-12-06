#ifndef DISC_COVER_LIMITS_H
#define DISC_COVER_LIMITS_H
/* BIP publisher and UI must accept the same encoded object size. */
#define DISC_BT_COVER_MAX_BYTES 512000u
/* Direct's UDP cover assembly uses a 64-bit bitmap of 1024-byte pieces.
 * Keep its existing wire contract independent from the shared decode buffer. */
#define DISC_DIRECT_COVER_WIRE_MAX_BYTES 49152u
#endif
