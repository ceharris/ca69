.export one_code, one_data, one_size
.import two_code, two_data, two_size
one_code:
        .byte $11
        .dbyt two_code, two_data, two_size
.segment "DATA"
one_data:
        .byte $12, $13
one_size = one_data - one_code
