; .org and .reloc inside a segment.
start:  .dbyt   start, mid
        .org    $8000
abs:    .dbyt   abs, *, start
        .byte   * - abs
        .reloc
mid:    .dbyt   mid, abs
