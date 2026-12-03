# Editing in VS Code

ca69's source has an extension for [Visual Studio
Code](https://code.visualstudio.com/) in `editors/vscode`. It
highlights ca69 sources and ld69's configuration files, and turns the
tools' messages into the editor's list of problems.

## Installing

The extension is built from ca69's source, with
[Node.js](https://nodejs.org/) 20 or later, into a `.vsix` file that
VS Code installs:

```
cd editors/vscode
npm install
npm run package
code --install-extension ca69-0.1.0.vsix
```

(`code` is VS Code's command; on macOS, its command palette's
**Shell Command: Install 'code' command in PATH** puts it on the path.
**Extensions: Install from VSIX...**, in the command palette, installs
the file too.) The extension's version is the tools' version.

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

## Problems

The extension's problem matchers, `$ca69`, `$ld69` and `$tr69`, read
the tools' messages, `file:line:column: error: message` and the like,
into VS Code's Problems view, where each one leads to its line. A
`note`, such as where a symbol was first defined, becomes an
information. A message without a place (`ld69: error: cannot open
...`) stays in the terminal.

A task names the matchers in its `problemMatcher`. This one, in the
workspace's `.vscode/tasks.json`, runs `make` as the build task
(**Run Build Task**, Shift+Cmd+B or Ctrl+Shift+B):

```json
{
    "version": "2.0.0",
    "tasks": [
        {
            "label": "make",
            "type": "shell",
            "command": "make",
            "group": { "kind": "build", "isDefault": true },
            "problemMatcher": ["$ca69", "$ld69"]
        }
    ]
}
```
