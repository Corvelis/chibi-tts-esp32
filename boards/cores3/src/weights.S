#include "voice.h"
.section .rodata.chibi,"a"
.balign 128
// Keep model offsets stable for differential updates from version 0.4.0.

.global s3_tts
s3_tts:
.incbin "../../work/tts.raw"
.balign 128
.global s3_yomi
s3_yomi:
.incbin "../../work/yomi-active.raw"
.global s3_yomi_end
s3_yomi_end:
.balign 16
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
