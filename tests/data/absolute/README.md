# Tests of `ca69 -A`

`blocks.s` (with `blocks.inc`) is assembled with `-A`: its blocks are
out of order, one only reserves space, and there is padding with a
value, padding without one, and reserved space at the end.

- `blocks.code`: `ca69 --absolute --dump-code blocks.s`.
- `blocks.cfg`: the configuration `--ld-config` writes.
- `blocks.bin`, `blocks-fill.bin`, `blocks.s19`, `blocks.hex`: ld69's
  output with that configuration, and with it changed to a fill of
  `$EA`, to S-records and to Intel HEX (`tests/absolute_format.cmake`,
  as cl69 -A will change it).

The images were checked against lwasm 4.23, with the same program
written at fixed addresses: `org` for each block, the padding as `fcb`,
the second `.align` as an `org`, `.res` as `rmb`, and `>` forcing
extended addressing for `ACIA_DATA` and `puts`. `lwasm --format=srec`
gave the same bytes at the same addresses as `blocks.s19` and
`blocks.hex` (`srec_cmp`), and `srec_cat lw.srec -fill 0 0x1000 0x1204
-offset -0x1000 -o ref.bin -binary` (or `-fill 0xEA`) gave
`blocks.bin` (`blocks-fill.bin`).

`same.code` is `--dump-code` of `same.s`. `errors.s` and
`code-first.s` are the errors, matched in `tests/CMakeLists.txt`.
