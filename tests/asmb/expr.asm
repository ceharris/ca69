* Expressions: ASMB's precedence (unary + -; << >>; * /; binary + -;
* relations; !; & and |), 16-bit unsigned arithmetic, relations true as
* $FFFF, numbers and characters, * in a list, and names, whose case
* counts, which may start with _, and of which only the first 6
* characters count.
        ORG     $1000
        FDB     2+3<<1
        FDB     2*3<<1
        FDB     1<<2*3
        FDB     1|2&4
        FDB     1&2|4
        FDB     3=3,3=4,1<>2,2>=2,2<=1
        FDB     1<2,-1<1,1<-1,$FFFF>1
        FDB     10>5+6
        FDB     2<1|8
        FDB     !0,!5,!1=1,!1+1,1+!0,!-1
        FDB     -1<<1,-1>>1
        FDB     6/2*3,7/2,-7/2,40000/3,5/0
        FDB     300*300,$FFFF+2,3-5,-(2+3),+5
        FDB     2*(3+4)
        FDB     'A,'A+1,'a,''
        FDB     %1010,@17,$1F,$ffff
        FDB     *,*+2,*
        FCB     *,*
        FCB     $1FF,-1,-129
        FDB     70000
LONGLABEL FCB   1
        FDB     LONGLA
abc     FCB     2
ABC     FCB     3
        FDB     abc,ABC
X_1     FCB     4
        FDB     X_1
_X      FCB     5
        FDB     _X
        END
