#include "voice.h"
.section .rodata.weights,"a"
.balign 128
.global chibi_weights
chibi_weights:
.incbin "model.lzma"
.global chibi_weights_end
chibi_weights_end:
.balign 16
.global stage_assets
stage_assets:
.incbin "stage.lzma"

.balign 128
#if CHIBI_DISTILL
.global chibi_decoder
chibi_decoder:
.incbin "decoder.bin"

#endif
