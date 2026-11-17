# mk2emu: the SB 6809 Mk2 for usim. A developer tool: see README.md.
#
#     make                      build mk2emu against ../../../usim
#     make USIM=/path/to/usim   ... against another checkout
#
# usim's library is built first (make -C $(USIM) libusim.a). Extra
# compiler options go in EXTRA (passed to usim's build too).

USIM     ?= ../../../usim
CXX      ?= c++
EXTRA    ?=
CXXFLAGS ?= -std=c++20 -Wall -Wextra -O2
USIM_CXX  = $(CXX) --std=c++20 -Wall -Wextra -Werror $(EXTRA)

mk2emu: mk2.cpp $(USIM)/libusim.a
	$(CXX) $(CXXFLAGS) $(EXTRA) -D_POSIX_SOURCE -I$(USIM) mk2.cpp $(USIM)/term.cpp \
		-L$(USIM) -lusim -o $@

$(USIM)/libusim.a:
	$(MAKE) -C $(USIM) CXX="$(USIM_CXX)" libusim.a

.PHONY: clean
clean:
	$(RM) mk2emu
