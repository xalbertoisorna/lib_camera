// Copyright 2024-2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
// Based on lookup8.S from xalbertoisorna/test_histeq.

/*
 void img_lookup8(int8_t *buf, unsigned n, unsigned stride, const uint8_t lut[256]);

 In place LUT on every stride-th byte: buf[k * stride] = lut[(uint8_t)buf[k * stride]], k = 0..n-1.
 Scalar, 16 elements per loop, the first n % 16 handled by skipping blocks (bru).
 RGB channel c: (ptr + c, n_pix, 3, lut_c). YUYV Y bytes: (row, n_pix, 2, lut).
*/

.text
.issue_mode dual

#define FUNCTION_NAME   img_lookup8
#define NSTACKWORDS     2

#define Y               r0  // output base (buf)
#define idx             r1  // byte index, from n * stride down to 0
#define stride          r2
#define LUT             r3
#define data            r4
#define skip            r5
#define X               r11 // input base (buf - stride)

#define BLOCK_SIZE      3
#define BLOCK           {                         ; ld8u data, X[idx]       } ; \
                        { sub idx, idx, stride    ; ld8u data, LUT[data]    } ; \
                          st8 data, Y[idx]

.align 16
.globl FUNCTION_NAME
.type FUNCTION_NAME, @function
.cc_top FUNCTION_NAME.func, FUNCTION_NAME

FUNCTION_NAME:
    dualentsp NSTACKWORDS
    std r4, r5, sp[0]

    // skip = BLOCK_SIZE * (16 - n % 16)
    { mov r11, r1             ; ldc skip, 16            }
    { zext r11, 4             ;                         }
    { sub r11, skip, r11      ; ldc skip, BLOCK_SIZE    }
    mul skip, r11, skip
    mul idx, r1, stride
    { sub X, Y, stride        ; bf idx, .Lend           }
    {                         ; bru skip                }

.Lloop:
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    BLOCK
    {                         ; bt idx, .Lloop          }

.Lend:
    ldd r4, r5, sp[0]
    retsp NSTACKWORDS

.cc_bottom FUNCTION_NAME.func
.set    FUNCTION_NAME.nstackwords, NSTACKWORDS; .globl  FUNCTION_NAME.nstackwords
.set    FUNCTION_NAME.maxcores,1; .global FUNCTION_NAME.maxcores
.set	FUNCTION_NAME.maxtimers,0; .globl FUNCTION_NAME.maxtimers
.set	FUNCTION_NAME.maxchanends,0; .globl	FUNCTION_NAME.maxchanends
.size FUNCTION_NAME, .-FUNCTION_NAME
