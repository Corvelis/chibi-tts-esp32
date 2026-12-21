#include "voice.h"
.section .rodata.chibi,"a"
.balign 128

.global s3_tts
s3_tts:
.incbin "../../work/tts.raw"
.balign 128
.global s3_stage
s3_stage:
.incbin "../../work/stage.lzma"

.balign 128
#if CHIBI_DISTILL
.global chibi_decoder
chibi_decoder:
.incbin "../../work/decoder.bin"
.balign 16

#endif
