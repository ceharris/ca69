.export two_code, two_data, two_size
.import one_code, one_data, one_size
.segment "DATA"
two_data:
        .byte $22
        .dbyt one_data, one_size
.code
two_code:
        .byte $21
        .dbyt one_code
two_size = two_code - two_data
