//
// mk2emu: the SB 6809 Mk2 for usim (github.com/raybellis/usim).
//
// RAM from $0000 to $7FFF, ROM from $8000 to $FFFF (loaded from an Intel
// HEX file, as ld69 writes it), and an MC6850 ACIA at $80F0 (control and
// status) and $80F1 (data), on FIRQ, which the ROM's vectors use for the
// ACIA. The ACIA is attached before the ROM, so it answers at its two
// addresses: usim gives each access to the first device attached there.
//
//     mk2emu rom.hex              the console on the terminal; ~. quits
//     mk2emu -i input rom.hex     input from a file, output to stdout
//     mk2emu -l prog.hex ...      also load an Intel HEX file into RAM
//     mk2emu -i input -q 2000000 rom.hex
//                                 type each line once the Mk2 is quiet
//
// -l loads a program (any number of times) the way a monitor's loader
// would put it in memory, checking each record strictly: its checksum,
// and type 00 or 01 only. The ROM is loaded by usim's own Intel HEX
// reader.
//
// With -i, input starts once the monitor has printed its first prompt
// ('>'): the ROM resets the ACIA as it starts, which would lose a
// character received before. The run ends -c cycles (default 2000000)
// after the last character of input has been taken. With -q cycles, each
// line of input waits until the Mk2 has printed nothing for that many
// cycles, as someone at the terminal waits for a prompt: a program that
// clears its RAM as it starts (BASIC) loses what was typed before.
//
// A developer tool (docs/PLAN.md, "Loading in an emulator"): building
// ca69 and running its tests never need it. See README.md.
//

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "mc6809.h"
#include "mc6850.h"
#include "memory.h"
#include "term.h"

namespace {

// The ACIA's other side, for -i: characters from a file, output to stdout.
class ScriptIO : public mc6850_impl, public ActiveDevice {
public:
	ScriptIO(USim& sys, std::vector<Byte> input, unsigned long linger, unsigned long pause)
		: sys(sys), input(std::move(input)), linger(linger), pause(pause) {}

	bool poll_read() override {
		if (!started || next >= input.size())
			return false;
		bool line_start = next == 0 || input[next - 1] == '\r' || input[next - 1] == '\n';
		return !line_start || quiet >= pause;
	}

	Byte read() override {
		return input[next++];
	}

	void write(Byte ch) override {
		fputc(ch, stdout);
		quiet = 0;
		if (ch == '>')
			started = true;
	}

	void reset() override {}

	void tick(uint8_t cycles) override {
		quiet += cycles;
		if (next < input.size())
			return;
		after += cycles;
		if (after >= linger)
			sys.halt();
	}

private:
	USim& sys;
	std::vector<Byte> input;
	size_t next = 0;
	bool started = false;
	unsigned long linger;
	unsigned long pause;
	unsigned long quiet = 0; // cycles since the Mk2 last printed
	unsigned long after = 0;
};

void usage()
{
	fprintf(stderr, "usage: mk2emu [-l program.hex]... [-i input-file [-c cycles] [-q cycles]] "
			"rom.hex\n");
	exit(EXIT_FAILURE);
}

[[noreturn]] void bad_hex(const char* path, unsigned line, const char* why)
{
	fprintf(stderr, "mk2emu: %s:%u: %s\n", path, line, why);
	exit(EXIT_FAILURE);
}

int hex_digit(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

// Load an Intel HEX file into `ram` (addresses below its size).
void load_program(const char* path, RAM& ram, Word size)
{
	FILE* f = fopen(path, "r");
	if (!f) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	char buf[600];
	unsigned line = 0;
	bool ended = false;
	while (!ended && fgets(buf, sizeof buf, f)) {
		line++;
		size_t len = strcspn(buf, "\r\n");
		if (len == 0)
			continue;
		if (buf[0] != ':' || len % 2 != 1 || len < 11)
			bad_hex(path, line, "not an Intel HEX record");
		std::vector<Byte> rec;
		for (size_t i = 1; i < len; i += 2) {
			int hi = hex_digit(buf[i]), lo = hex_digit(buf[i + 1]);
			if (hi < 0 || lo < 0)
				bad_hex(path, line, "not a hex digit");
			rec.push_back(static_cast<Byte>(hi << 4 | lo));
		}
		Byte sum = 0;
		for (Byte b : rec)
			sum = static_cast<Byte>(sum + b);
		if (sum != 0)
			bad_hex(path, line, "bad checksum");
		if (rec[0] != rec.size() - 5)
			bad_hex(path, line, "wrong byte count");
		Word addr = static_cast<Word>(rec[1] << 8 | rec[2]);
		if (rec[3] == 0x01) {
			ended = true;
		} else if (rec[3] != 0x00) {
			bad_hex(path, line, "a record type other than 00 or 01");
		} else {
			for (size_t i = 0; i < rec[0]; i++, addr++) {
				if (addr >= size)
					bad_hex(path, line, "an address outside RAM");
				ram.write(addr, rec[4 + i]);
			}
		}
	}
	fclose(f);
	if (!ended)
		bad_hex(path, line, "no end record");
}

std::vector<Byte> read_file(const char* path)
{
	FILE* f = fopen(path, "rb");
	if (!f) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	std::vector<Byte> data;
	int c;
	while ((c = fgetc(f)) != EOF)
		data.push_back(static_cast<Byte>(c));
	fclose(f);
	return data;
}

} // namespace

int main(int argc, char* argv[])
{
	const char* input_path = nullptr;
	std::vector<const char*> programs;
	unsigned long linger = 2000000;
	unsigned long pause = 0;
	int i = 1;
	for (; i < argc && argv[i][0] == '-'; i++) {
		if (strcmp(argv[i], "-l") == 0 && i + 1 < argc)
			programs.push_back(argv[++i]);
		else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc)
			input_path = argv[++i];
		else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc)
			linger = strtoul(argv[++i], nullptr, 0);
		else if (strcmp(argv[i], "-q") == 0 && i + 1 < argc)
			pause = strtoul(argv[++i], nullptr, 0);
		else
			usage();
	}
	if (i != argc - 1)
		usage();
	const char* rom_path = argv[i];

	const Word ram_size = 0x8000;
	const Word rom_base = 0x8000;
	const Word rom_size = 0x8000;

	mc6809 cpu;
	std::unique_ptr<Terminal> term;
	std::shared_ptr<ScriptIO> script;
	mc6850_impl* io;
	if (input_path) {
		script = std::make_shared<ScriptIO>(cpu, read_file(input_path), linger, pause);
		io = script.get();
	} else {
		term = std::make_unique<Terminal>(cpu);
		io = term.get();
	}

	auto ram = std::make_shared<RAM>(ram_size);
	auto rom = std::make_shared<ROM>(rom_size);
	auto acia = std::make_shared<mc6850>(*io);

	cpu.attach(acia, 0x80f0, 0xfffe); // first: it answers at $80F0-$80F1
	cpu.attach(ram, 0x0000, static_cast<Word>(~(ram_size - 1)));
	cpu.attach(rom, rom_base, static_cast<Word>(~(rom_size - 1)));
	if (script)
		cpu.attach(std::static_pointer_cast<ActiveDevice>(script));

	cpu.FIRQ.bind([&]() { return static_cast<bool>(acia->IRQ); });

	rom->load_intelhex(rom_path, rom_base);
	for (const char* p : programs)
		load_program(p, *ram, ram_size);

	cpu.reset();
	cpu.run();
	fflush(stdout);
	return EXIT_SUCCESS;
}
