; Assembled by the object-file tests; od69 prints it as object.od69.
        .import putc, table
        .export start, count, msg

count = msg_end - msg

start:  ldx     #msg
loop:   lda     ,x+
        jsr     putc
        cmpx    #msg_end
        bne     loop
        ldb     table+2,x
        lbra    done

        .segment "DATA"
msg:    swi
        swi2
msg_end:

        .segment "CODE"
done:   leax    msg,pcr
        beq     msg_end
        rts
