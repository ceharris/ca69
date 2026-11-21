; %S where startaddr.cfg reads it, before and after its STARTADDRESS.
.import __M_START__, __N_START__
here:   .dbyt __M_START__, __N_START__, here
