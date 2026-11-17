		.include "acia.h.s"
		.include "ascii.h.s"
		.include "ansi.h.s"
		.include "cc.h.s"
		.include "registers.h.s"
		.include "stdio.h.s"
	

PARAGRAPH_LEN	= 16
INPUT_BUF_SIZE	= 80

		.segment "DATA"
input_buf:
		.res INPUT_BUF_SIZE
input_buf_end:


		.segment "BASIC"
		.incbin "msbasic.bin"

		.segment "CODE"
		jmp acia_putc
		jmp acia_getc
message:
		ansi_home
		ansi_erase_display
		.byte "SB 6809 Mk2 Monitor"
		.byte LF,LF,BEL,NUL
ihex_prompt: 	
		.byte "<Ctrl-C to stop>"
		.byte LF,NUL
syntax_msg:
		.byte "syntax error"
		.byte LF,BEL,NUL
checksum_msg:
		.byte "bad checksum"
		.byte LF,BEL,NUL

		.export monitor
monitor:
		ldx #$4000
@wait:
		leax 1,x
		bne @wait

		lds #$0200		; put stack at top of page 1
		jsr cinit		; initialize the console
		andcc #~FLAG_F		; enable FIRQ

		; display startup message
		ldx #message
		jsr cputs

		ldd #0
		std <w1
command:
		; get next command
		jsr show_prompt
		ldb #INPUT_BUF_SIZE
		ldx #input_buf
		jsr cgets		; get null-terminated input string
		pshs a			; preserve terminating cahr
		lda #LF
		jsr cputc
		puls a			; recover terminating char
		cmpb #0			; how many chars input?
		beq command		; go if no input
		cmpa #CTRL_C		; input terminated by <Ctrl-C>?
		beq command		; go get next command
		; process the input
		ldx #input_buf
		jsr range_arg		; parse an address range
		bcc @error
		sta <b0			; save arg count
		bne @match_command	; go if address range provided
		; if no address range, use default start address saved in w2
		ldd <w2
		std <w1		
@match_command:
		lda ,x			; fetch char that terminated range
		beq peek		; peek if end of input
		cmpa #':'
		beq poke		; poke if ':'
		cmpa #'*'
		beq fill		; fill if '*'
		anda #$df		; convert to upper case
		cmpa #'H'
		beq ihex		; load Intel hex if 'H'
		cmpa #'I'
		beq ijump		; indirect jump if 'I'
		cmpa #'J'
		beq jump		; jump if 'J'
		cmpa #'K'
		beq call		; call if 'K'
@error:
		; ring the bell
		lda #BEL
		jsr cputc
		jmp command

peek:
		lda <b0			; fetch range arg count
		deca			; A = arg count - 1
		bne @peek_two_args	; go if two args
		; if one arg, default to one page (256 bytes) of output
		ldd <w1			; fetch start address
		inca			; increment MSB
		std <w2			; store end address
@peek_two_args:
		jsr peek_range
		jmp command

poke:
		jsr poke_range
		jmp command

fill:
		jsr fill_range
		jmp command

ihex:
		jsr ihex_load
		jmp command

ijump:
		ldx <w1
		jmp [,x]

call:
		ldd #command
		pshs d
jump:
		jmp [w1]



;-----------------------------------------------------------------------
; show_prompt
; Print the command prompt.
; 
; On entry:
;	w1 = starting address of current rnage
;
show_prompt:
		ldd <w1
		std <w2
		jsr phex8
		tfr b,a
		jsr phex8
		lda #'>'
		jsr cputc
		lda #SPC
		jsr cputc
		rts

;-----------------------------------------------------------------------
; peek_range:
; Peek at memory over a range of addresses.
; 
; On entry:
;	w1 = starting address of the range (inclusive)
;	w2 = ending address of the range (exclusive)
;
; On return:
;	X, Y w0 clobbered

peek_range:
		ldd <w1
		andb #$f0
		std <w0
@put_paragraph:
		ldx <w0
		tfr x,d
		jsr phex8
		tfr x,d
		tfr b,a
		jsr phex8
		lda #':'
		jsr cputc
		pshs x
		ldy #PARAGRAPH_LEN
@put_next_hex:
		lda #SPC
		jsr cputc
		jsr peek_check_skip
		bcs @skip_hex
		lda ,x
		jsr phex8
		bra @next_hex
@skip_hex:
		lda #SPC
		jsr cputc
		jsr cputc
@next_hex:
		jsr peek_next
		bcc @put_next_hex
		;
		; output two spaces before ASCII display
		lda #SPC
		jsr cputc
		jsr cputc
		puls x
		ldy #PARAGRAPH_LEN
@put_next_asc:
		jsr peek_check_skip
		bcs @skip_asc
		lda ,x
		jsr pasc8
		bra @next_asc
@skip_asc:
		lda #SPC
		jsr cputc
@next_asc:
		jsr peek_next
		bcc @put_next_asc
		; output end of line
		lda #LF
		jsr cputc
		;
		; are we done?
		stx <w0
		tfr x,d
		subd <w2
		bcs @put_paragraph
		rts


;----------------------------------------------------------------------
; peek_next:
; Increment the peek address pointer and decrement that paragraph
; counter. Output additional spaces for separating each half paragraph
; as needed.
;
; On entry:
;	X = peek address pointer
;	Y = paragraph counter
;
; On return:
;	B clobbered
;	X++
;	Y--
; 	carry set iff at end of paragraph
;
peek_next:
		leax 1,x
		leay -1,y
		bne @check_separator
		orcc #FLAG_C		; signal end of paragraph
		rts
@check_separator:
		tfr y,d
		cmpb #PARAGRAPH_LEN/2
		bne @not_paragraph_end
		; print an extra space
		lda #SPC
		jsr cputc
@not_paragraph_end:
		andcc #~FLAG_C		; signal not end of paragraph
		rts


;-----------------------------------------------------------------------
; peek_check_skip:
; Check whether the current peek address is outside of the specified 
; and should therefore be skipped in the peek output.
;
; On entry:
;	X = current peek address
;
; On return:
;	carry set if current address should be skipped
;	w0 = current address
;
peek_check_skip:
		stx <w0			; w0 = current peek address
		tfr x,d			; D = current
		subd <w1		; D = current - start
		bcc @check_end		; no carry => current >= start
		rts			; return with carry set
@check_end:
		ldd <w2			; D = end
		subd #1
		subd <w0		; D = end - 1 - current
		rts			; return with carry result


;-----------------------------------------------------------------------
; fill_range:
; Fills memory over a range of addresses using the byte stored in the
; first address of the range.
;
; On entry:
;	w1 = start address of the range (inclusive)
;	w2 = end address of the range (exclusive)
;
; On return:
;	A, X, Y clobbered
;
fill_range:
		ldd <w2			; fetch end address
		subd <w1		; D = length to fill
		subd #1			; first byte already filled
		tfr d,y			; Y = number of bytes to fill
		ldx <w1			; X = starting address
@do_fill:
		lda ,x+			; fetch fill byte; increment X
		sta ,x
		leay -1,y		; decrement Y
		bne @do_fill
		rts

;-----------------------------------------------------------------------
; poke_range:
; Pokes input bytes in hexadecimal representation into consecutive 
; memory addresses beginning at the start address of a range.
;
; On entry:
;	w1 = starting address (inclusive)
;
poke_range:
		leax 1,x		; skip ':' command
		ldy <w1			; fetch starting address
@next_char:
		lda ,x			; fetch next input char
		bne @examine_char	; go if not end of input
		rts
@examine_char:
		jsr is_hex		; it is hexadecimal?
		bcs @poke_byte		; go poke something
		leax 1,x		; next input position
		cmpa #SPC		; it is a space?
		beq @next_char		; skip it
		cmpa #TAB		; it is a tab?
		beq @next_char		; skip it
		lda #BEL
		jsr cputc		; ring the bell
		rts
@poke_byte:
		jsr hex2bin		; parse hex input
		sta ,y+			; store byte, increment Y
		bra @next_char


;-----------------------------------------------------------------------
; ihex_load:
; Reads Intel hex records from console input into memory.
;
ihex_load:
		; display prompt message
		ldx #ihex_prompt
		jsr cputs

@next_rec:
		; read a line of input
		ldb #INPUT_BUF_SIZE
		ldx #input_buf
		jsr cgets
		tfr a,b			; preserve terminating char
		lda #LF
		jsr cputc		; newline
		tfr b,a			; restore terminating char
		cmpa #CTRL_C		; termianted by Ctrl-C?
		bne @find_rec
		rts
@find_rec:
		lda ,x+			; fetch next input char
		beq @next_rec		; next record on null terminator
		cmpa #':'		; start of record?
		bne @find_rec		; ignore if not start of record
		lda #0
		sta <b2			; b2 = initial checksum
		; read record length
		jsr @read_byte		; read a hex byte
		bcc @syntax_error	; go if malformed
		sta <b1			; store record length
		; read address MSB
		jsr @read_byte		; read a hex byte
		bcc @syntax_error	; go if malformed
		sta <w1			; w1 MSB = address MSB
		; read address LSB
		jsr @read_byte		; read a hex byte
		bcc @syntax_error	; go if malformed
		sta <w1+1		; w1 LSB = address LSB
		ldy <w1			; Y = target address
		; read record type
		jsr @read_byte		; read a hex byte
		bcc @syntax_error	; go if malformed
		cmpa #0
		beq @data_rec		; go if type 0 (data record)
		cmpa #1
		bne @syntax_error	; go if not type 1 (EOF record)
		; end of file record
		jsr @read_byte		; read checksum
		lda <b2			; fetch checksum
		bne @checksum_error	; go if checksum isn't zero
		rts
@data_rec:
		lda <b1			; A = record length
		beq @data_rec_end	; go if remaining length is 0
		dec <b1			; remaining length--
		jsr @read_byte		; read a hex byte
		bcc @syntax_error	; go if malformed
		sta ,y+			; store data byte; increment
		bra @data_rec		; next byte
@data_rec_end:
		jsr @read_byte		; read checksum
		bcc @syntax_error	; go if malformed
		lda <b2			; fetch checksum
		beq @next_rec		; next record if checksum ok
@checksum_error:
		ldx #checksum_msg
		bra @error
@syntax_error:
		ldx #syntax_msg
@error:
		jsr cputs
		rts
@read_byte:
		jsr hex2bin
		cmpb #2			; at least two hex digits?
		bhs @update_checksum
		andcc #~FLAG_C		; indicate error
		rts
@update_checksum:
		tfr a,b			; B = input byte
		addb <b2		; add in current checksum
		stb <b2			; store result
		orcc #FLAG_C		; indicate success
		rts	
			

;-----------------------------------------------------------------------
; range_arg:
; Parse an address range from the input buffer.
;
; On entry:
;	X = pointer to the next character in the input buffer
;
range_arg:
		jsr address_arg		; parse an address arg
		bcs @parse_range	; go if we have an address
		lda #0			; range has no args
		bra @done
@parse_range:
		std <w1			; store start of range
		lda ,x			; fetch next input char
		beq @range_start_only	; go if end of input
		cmpa #'-'		; is it 'start-end'?
		beq @range_start_end	
		cmpa #'+'		; is it 'start+length'?
		beq @range_start_length
		jsr is_hex		; it is hexadecimal?
		bcs @error		; address arg too big
@range_start_only:
		lda #1			; range has one arg
		orcc #FLAG_C		; set carry
		rts
@range_start_end:
		leax 1,x		; skip delimiter
		jsr address_arg		; parse another address arg
		bcc @error		; go if no arg found
		addd #1			; end of range is exclusive
		std <w2			; store end of range
		bra @two_args
@range_start_length:
		leax 1,x		; skip delimiter
		jsr address_arg		; parse another addres arg
		bcc @error
		addd <w1		; compute end address
		std <w2			; store end address
@two_args:
		lda #2
@done:
		orcc #FLAG_C		; set carry
		rts
@error:
		andcc #~FLAG_C		; clear carry
		rts


;-----------------------------------------------------------------------
; address_arg:
; Parse an address arg from the input buffer.
;
; On entry:
;	X = pointer to next character in the input buffer
;
; On return:
;	carry set iff an address arg was present in the buffer
;	D = address arg if carry set, otherwise unchanged
;	X = pointer to next character in the input buffer
;
address_arg:
		jsr hex2bin		; try to parse a byte
		bcs @found_one		; go if hex byte found
		rts			; return with carry clear
@found_one:
		sta <b1			; preserve converted byte
		jsr hex2bin		; try to parse another
		ldb <b1			; recover converted byte
		bcc @just_one		; go if none found
		exg a,b			; A=MSB, B=LSB
@just_one:
		orcc #FLAG_C		; set carry
		rts


;-----------------------------------------------------------------------
; hex2bin:
; Converts a string to an 8-bit binary value. Conversion stops after
; at most two hexadecimal digits have been converted or when a non-
; hexadecimal character is encountered in the input.
;
; On entry:
;	X points to current character of null-terminated input string
; 
; On return:
;	carry set iff at least one hexadecimal digit was converted
;	A is the converted value (or 0 if carry clear)
;	X points to the next character in the input string
;	B is the number of digits read
; 	b0 clobbered
;
hex2bin:
		; count number of hexadecimal digits in the input
		pshs x			; preserve input pointer
		ldb #0			; digit counter
@check_next:
		lda ,x			; fetch input character
		incb			; assume it's hex
		leax 1,x		; next input character
		jsr is_hex		; is it hex?
		bcs @check_next		; loop if so
		puls x			; recover input pointer
		decb			; B = number of hex digits
		bne @convert		; go if digits found
		tfr b,a			; A=0
		andcc #~FLAG_C		; clear carry
		rts
@convert:
		; initialize result
		lda #0			
		sta <b0
		; even or odd number of digits?
		tfr b,a			; A = digit count
		lsra			; set carry if odd count
		bcs @odd		; go if odd count
		; convert upper nibble
		lda ,x			; fetch hex digit
		leax 1,x		; next input character
		jsr htob4		; convert digit to binary
		; shift to upper nibble
		lsla
		lsla
		lsla
		lsla
		anda #$f0		; zero lower nibble
		sta <b0			; save it
@odd:
		; convert lower nibble
		lda ,x			; fetch hex digit
		leax 1,x		; next input character
		jsr htob4		; convert digit to binary
		ora <b0			; merge in upper nibble
		orcc #FLAG_C		; set carry
		rts


;-----------------------------------------------------------------------
; htob4: 
; Converts a hexadecimal digit to a 4-bit binary value.
;
; On entry:
;	A = ASCII character in ['0'..'9'] | ['A'..'F'] | ['a'..'b']
;
; On return:
;	A = converted value in range [0..15]
;
htob4:
		cmpa #'9'+1
		bcs @num_digit		; go if digit '0'..'9'
		anda #$df		; convert to upper case
		suba #7			; 'A'..'F' => $3A..$3F
@num_digit:
		suba #'0'		; $30..$3F => $0..$F
		rts


;-----------------------------------------------------------------------
; is_hex:
; Tests whetehr the character in A is an ASCII hexadecimal digit.
;
; On entry:
;	A = character to test
;
; On return:
;	carry set if and only if A contains an ASCII hexadecimal digit
;
is_hex:
		cmpa #'0'
		bcs @not_hex
		cmpa #'9'+1
		bcc @check_upper
		rts			; return with carry set
@check_upper:
		cmpa #'A'
		bcs @not_hex
		cmpa #'F'+1
		bcc @check_lower
		rts			; return with carry set
@check_lower:
		cmpa #'a'
		bcs @not_hex
		cmpa #'f'+1
		bcc @not_hex
		rts			; return with carry set
@not_hex:
		andcc #~FLAG_C		; clear carry
		rts


;-----------------------------------------------------------------------
; phex8:
; Displays a byte value in hexadecimal.
;
; On entry:
;	A = the byte to display
;
; On return:
;	A, B clobbered
;
phex8:
		pshs a			; preserve value to display
		; move upper nibble to lower nibble
		lsra
		lsra
		lsra
		lsra
		jsr phex4		; display upper nibble in hex
		puls a			; recover value to display
		jsr phex4		; display lower nibble in hex
		rts


;-----------------------------------------------------------------------
; phex4:
; Displays a 4-bit value in hexadecimal.
;
; On entry:
;	A = the value to display
;
; On return:
;	A clobbered
;
phex4:
		anda #$f		; isolate lower nibble
		adda #'0'		; convert to '0'..'9'+
		cmpa #'9'+1
		bcs @no_adjust		; go if in ['0'..'9']
		adda #7+$20		; put in range ['a'..'f']
@no_adjust:
		; display hexadecimal digit
		jsr cputc
		rts


;-----------------------------------------------------------------------
; pasc8:
; Displays the ASCII representation of an 8-bit value.
;
; On entry:
; 	A = 8-bit value to display
;
pasc8:
		cmpa #SPC
		bcs @put_dot
		cmpa #DEL
		bcc @put_dot
		jsr cputc
		rts
@put_dot:
		lda #'.'
		jsr cputc
		rts
