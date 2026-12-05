# Editing in VS Code

ca69's source has an extension for [Visual Studio
Code](https://code.visualstudio.com/) in `editors/vscode`. It
highlights ca69 sources and ld69's configuration files, explains and
completes what is written in them, finds where names are defined,
builds programs with `cl69`, and turns the tools' messages into the
editor's list of problems.

## Installing

The extension is on the Visual Studio Marketplace as
[`ceharris.ca69`](https://marketplace.visualstudio.com/items?itemName=ceharris.ca69):
search for **ca69** in VS Code's Extensions view, or install it from
a shell:

```
code --install-extension ceharris.ca69
```

(`code` is VS Code's command; on macOS, its command palette's
**Shell Command: Install 'code' command in PATH** puts it on the path.)
The extension's version is the tools' version.

Editors built from VS Code's source that use
[Open VSX](https://open-vsx.org/extension/ceharris/ca69) instead of
the Marketplace, such as VSCodium and Cursor, find it there, under the
same name.

Each release of ca69 on GitHub also has the extension as a `.vsix`
file, which **Extensions: Install from VSIX...**, in the command
palette, installs, or `code --install-extension ca69-1.1.1.vsix`. It
can be built from ca69's source too, with
[Node.js](https://nodejs.org/) 22 or later:

```
cd editors/vscode
npm install
npm run package
code --install-extension ca69-1.1.1.vsix
```

## Files

The extension knows two languages, **ca69** and **ld69
configuration**, and gives a file one by its name:

| Files | Language |
|---|---|
| `.s`, `.s69`, `.inc` | ca69 |
| `.ld69` | ld69 configuration |
| `.cfg`, if it is a configuration | ld69 configuration |

A `.cfg` file is taken to be a configuration if, after any comments
and blank lines, it starts with a section: `MEMORY`, `SEGMENTS`,
`FILES`, `SYMBOLS` or `FEATURES`, then `{`. Other `.cfg` files are
left as they are. The setting **ca69.detectLinkerConfigs** turns
this off.

For any other names, VS Code's `files.associations` setting maps
them, and always wins. To edit sources named `.asm` as ca69 sources,
for instance, and configurations named `.lnk`, put this in the
workspace's `.vscode/settings.json`:

```json
{
    "files.associations": {
        "*.asm": "ca69",
        "*.lnk": "ld69-config"
    }
}
```

The status bar shows a file's language, and choosing it there changes
the language of the file that is open.

## Highlighting

In a source, the extension colors:

- labels, including `@cheap:` labels and unnamed ones (`:`), and
  references to unnamed labels (`:+`, `:--`);
- mnemonics, with the 6309's in a scope of their own
  (`keyword.other.opcode.6309.ca69`), so that a color theme can show
  them apart from the 6809's;
- directives, with the blocks (`.proc`, `.macro`, ...) and the
  conditionals (`.if`, ...) apart from the rest, and the names they
  define: a scope's, a structure's, a macro's or a `.define`'s;
- calls of macros: a name where a mnemonic or directive would be;
- constants being defined (`name = value`, `name .set value`), and
  the members of a structure (`count .byte`);
- in an instruction's operand, registers (`,x+`, `a,y`, `tfr a,dp`)
  and the marks that force an operand's size (`<`, `>`, `<<`, `dp:`,
  `ext:`, `b5:`, `b8:`, `b16:`);
- the functions (`.lobyte`, `.sizeof`), the operators written as words
  (`.and`, `.mod`) and `.paramcount`, `.time` and `.version`;
- numbers, characters, strings, comments and operators.

The words of ca65 that ca69 doesn't support (see
[Directives](ca69-directives.md#not-supported)) show as errors, and
so does an operator written as a word, `.paramcount`, `.time` or
`.version` at the start of a statement.

Highlighting reads each line on its own, so it can't know everything
ca69 does. A label named as a register (`x`) colors as the register
in an operand. With `.feature leading_dot_in_identifiers`, a macro
whose name starts with `.` colors as a macro only where a statement
starts, and the 6309's mnemonics color as mnemonics even in a 6809
source, where they aren't reserved.

In a configuration, it colors the sections, the memory areas,
segments, symbols and files that entries describe, the attributes and
the words they take (`ro`, `yes`, `srec`), `%O` and `%S`, numbers,
strings and comments. `FORMATS`, `CONDES` and the attribute `bank`,
which ld69 doesn't support, show as errors.

## Editing

The editor's **Toggle Line Comment** uses `;` in sources and `#` in
configurations; **Toggle Block Comment** uses `/* */`, which
`.feature c_comments` allows. Brackets and quotes are closed as they
are typed. In a source, `.proc`, `.scope`, `.macro`, `.repeat`,
`.struct`, `.union`, `.enum` and `.if` fold to their ends; in a
configuration, the sections fold.

## Help while editing

In a source, the extension reads it, and the files it includes, for
the help below. It reads them as text, without
assembling them, so what it knows is what the lines say: a name that
a macro's expansion or a `.define` makes isn't known to it, and
neither are the effects of `-D`, `-i` or `.case`.

**Hover.** Holding the pointer over a word explains it:

- a directive or function: its form and what it does, from
  [Directives](ca69-directives.md);
- a mnemonic: what the instruction does, whether it is the 6309's,
  and its addressing modes, each with its opcode;
- a name: the line that defines it, and the file that line is in if
  it is another;
- in a configuration, a section or an attribute: what it is, and the
  words it takes; a segment's `load` or `run`: the memory area's
  line.

**Completion.** Typing offers, where a statement starts, the
directives, the mnemonics and the macros, and in an operand, the
functions and the names that can be used there without `::`: those of
the scope and the surrounding scopes, the cheap locals since the last
ordinary label, and the names of the files included. In a
configuration, it offers the sections, each section's attributes, and
the words an attribute takes (for a segment's `load` and `run`, the
memory areas).

**Outline.** The Outline view, the breadcrumbs above the editor and
**Go to Symbol in Editor** (Shift+Cmd+O or Ctrl+Shift+O) list a
source's labels, constants and variables, with those of each `.proc`,
`.scope`, `.struct`, `.union`, `.enum` and `.macro` under it, and each
`.segment` (or `.code`, `.data`, ...) where it changes the segment.
Cheap locals and unnamed labels aren't listed. A configuration's
outline lists its sections and their entries.

**Go to definition.** **Go to Definition** (F12, or Cmd or Ctrl and a
click) on a name goes to where it is defined, as ca69 looks for it:

- `name` in the current scope, then in each surrounding scope;
  `scope::name` and `::name` as written; a cheap local among those
  since the last ordinary label;
- then in the files the source includes, found as ca69 finds them:
  beside the source, then in the directories of the setting
  **ca69.includeDirs**, which takes the directories that `-I` gives
  ca69, relative to the workspace's folder:

  ```json
  {
      "ca69.includeDirs": ["include", "../common"]
  }
  ```

- and for a name the source imports (`.import`, or `.global` without
  defining it), in the source of the workspace that defines and
  exports it. Sources are the files named `.s`, `.s69` and `.inc`.

On an `.include`'s file name, it opens the file. In a configuration,
it goes from a segment's `load` or `run` to the memory area, and from
a name in a value to its entry in `SYMBOLS`.

## Building

The extension's build tasks run [`cl69`](cl69.md), which assembles
and links in one command, and installs with the other tools (see
[Building and installing](installing.md)). **Run Build Task** (Shift+Cmd+B or
Ctrl+Shift+B), in a source, offers these for it:

| Task | Runs |
|---|---|
| assemble *file* | `cl69 -c file`: the source to an object beside it |
| build *file* by its .org blocks | `cl69 -A file`: the source assembled with each `.org` starting a block, and linked with a configuration that places each block at its address (see [A program without a configuration](cl69.md#a-program-without-a-configuration--a)); offered for a source with a `.org` |
| build *file* with *cfg* | `cl69 -C cfg file`: the source assembled and linked, for each configuration in the workspace folder |

A configuration is an `.ld69` file, or a `.cfg` file that is one (see
[Files](#files)). The paths are relative to the workspace folder,
where `cl69` runs, and the output is named as `cl69` names it: after
the source, without its extension.

Two settings apply to every task:

| Setting | |
|---|---|
| **ca69.toolsPath** | The directory that holds `cl69`, absolute or relative to the workspace folder. Empty, the default, looks for it on the `PATH`. |
| **ca69.buildArgs** | Options for `cl69`, such as `["--cpu", "6309", "-g"]`. |

For a program of several sources, or other options, a task of the
type `cl69` in the workspace's `.vscode/tasks.json` names them: the
source (`file`), the configuration (`config`; without one, the source
is only assembled), whether to assemble it by its `.org` blocks
(`absolute`, `cl69 -A`; without `config`, the source is then linked
by its blocks, not only assembled), and more of `cl69`'s options
(`args`), which come before those of **ca69.buildArgs**:

```json
{
    "version": "2.0.0",
    "tasks": [
        {
            "label": "monitor",
            "type": "cl69",
            "file": "monitor.s",
            "config": "board.cfg",
            "args": ["-o", "monitor.bin", "-m", "monitor.map", "acia.s"],
            "group": { "kind": "build", "isDefault": true }
        }
    ]
}
```

Each extra source goes in `args`, since `cl69` takes options and files
in any order. A task that builds a source by its blocks as S-records:

```json
{
    "label": "hello",
    "type": "cl69",
    "file": "hello.s",
    "absolute": true,
    "args": ["-o", "hello.s19"]
}
```

`-A` takes one source, so a task with `absolute` and no `config` has
no other sources in `args`. The task's messages go to the Problems
view (below).

## Problems

The extension's problem matchers, `$cl69`, `$ca69`, `$ld69` and
`$tr69`, read the tools' messages, `file:line:column: error: message`
and the like, into VS Code's Problems view, where each one leads to
its line. A `note`, such as where a symbol was first defined, becomes
an information. A message without a place (`ld69: error: cannot open
...`) stays in the terminal. The `cl69` tasks use `$cl69`.

The four read the same messages, so a task names one of them in its
`problemMatcher`: with two, each message would be listed twice. This
one, in the workspace's `.vscode/tasks.json`, runs `make` as the build
task:

```json
{
    "version": "2.0.0",
    "tasks": [
        {
            "label": "make",
            "type": "shell",
            "command": "make",
            "group": { "kind": "build", "isDefault": true },
            "problemMatcher": "$cl69"
        }
    ]
}
```
