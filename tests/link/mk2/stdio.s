
		.include "ascii.h.s"
		.include "acia.h.s"
		.include "registers.h.s"
		.include "stdio.h.s"

		.segment "CODE"

;-----------------------------------------------------------------------
; cputc:
; Prints a single character on the console. A newline character (ASCII LF)
; is automatically translated to CR + LF for the console terminal.
;
; On entry:
;	A = the character to print
;
		.export cputc
cputc:
		cmpa #LF
		beq @newline
		jsr acia_putc
		rts
@newline:
		lda #CR
		jsr acia_putc
		lda #LF
		jsr acia_putc
		rts


;-----------------------------------------------------------------------
; cgets:
; Reads a string from the console input. The string is read one character
; at a time until an ASCII carriage return (CR) or Ctrl-C is input. 
; Rudimentary editing using either ASCII backspace (BS) or delete (DEL) 
; is supported. Ctrl-Y can be used to clear the entire input and start over.
;
; On entry:
;       X = address of a buffer
;	B = size of the buffer in bytes
; 
; On return:
; 	buffer at X contains a null-terminated string
;	B = number of characters placed into the buffer 
;            (less the null-terminator)
;	A = input character that terminated input, ASCII CR or CTRL_C
;
		.export cgets
cgets:
		pshs x
		lda #0
		sta <b0			; init character count
@next_char:
		jsr cwaitc
		cmpa #BS		; is it Backsapce?
		beq @delete_char
		cmpa #DEL		; is it Delete?
		beq @delete_char
		cmpa #CR		; is it Return?
		beq @done
		cmpa #CTRL_C		; is it Ctrl-C?
		beq @done
		cmpa #CTRL_Y		; is it Ctrl-Y?
		beq @clear_input
		cmpa #SPC		; is it some other control char?
		bcs @next_char
		cmpa #DEL+1		; is it outside ASCII range?
		bcc @next_char
		decb			; leave room for null terminator
		bne @store_char
		incb			; out of space
		lda #BEL
		jsr cputc		; ring the bell
		bra @next_char
@store_char:
		sta ,x			; store the character
		leax 1,x
		jsr cputc		; echo the character
		inc <b0			; char count++
		bra @next_char
@delete_char:
		lda <b0			; fetch char count
		beq @next_char		; go if no chars left
		leax -1,x
		dec <b0			; char count--
		incb			; buffer space++
		jsr @rubout
		bra @next_char
@clear_input:
		lda <b0			; fetch char count
		beq @next_char		; go if no chars left
		leax -1,x
		dec <b0			; char count--
		incb			; buffer space++
		jsr @rubout
		bra @clear_input
@rubout:
		lda #BS
		jsr cputc
		lda #SPC
		jsr cputc
		lda #BS
		jsr cputc
		rts
@done:
		ldb #0
		stb ,x			; null terminate the string
		ldb <b0			; B = number of chars input
		puls x
		rts
		
;-----------------------------------------------------------------------
; cputs:
; Prints a null-terminate string via console output.
;
; On entry:
;       X = string pointer
;
; On return:
;	X = pointer to null terminator
;
		.export cputs
cputs:
		lda ,x
		bne @put_char
		rts
@put_char:
		jsr cputc
		leax 1,x
		bra cputs


