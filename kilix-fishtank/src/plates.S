.section .rodata
.macro plate name
.global \name
.hidden \name
\name:
.incbin "build/\name\().z"
.global \name\()_end
.hidden \name\()_end
\name\()_end:
.endm
plate copperband
plate specimens_atlas
plate channel
.section .note.GNU-stack,"",@progbits
