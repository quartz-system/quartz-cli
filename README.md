# quartz CLI

This repository owns the quartz system command and interactive Scheme
shell. [TinyScheme](https://github.com/quartz-os-upstream/tinyscheme) is the
selected interpreter for the native shell.
Both clients use the same interfaces and authorization path for system
configuration and deployment. The reference build runs its existing
Guile entry point from `quartz-system` on the build host.

Build the pinned interpreter with `make fetch`, then run `make check`.
`make install` installs the shell as `quartz`. Start the REPL with
`quartz`, pass a Scheme file for a script, or use `quartz -c FORM`.
The interpreter is embedded and built with native extension loading disabled.

```scheme
(run "ls" "-l")
(cd "/tmp")
(install "console")
(install "./Console.gem")
(remove "console")
(gem "install" "org.gnome.console" "48.0.1")
```

`run` forwards literal arguments and returns the command's exit status.
To return a command status from a script, pass it to `quit`, as in
`(quit (run "true"))`. The gem commands use the same gem manager and signed
remote as the desktop. The preview keeps Bash as its login shell while
the quartz shell is available as a command.

The native shell can launch an interactive Bash session or run scripts
through the [Bash subsystem](https://github.com/quartz-system/bash-subsystem).
Use `(bash)` for an interactive session or `(bash "./script.sh" "argument")`
to run a script and receive its exit status.

The native Scheme interface uses forms such as `(list-directory "-l")`.
The same interactive prompt also accepts Bash-style command lines. Type
`ls -l` to call the directory-listing operation or `cd "/path with spaces"`
to change the quartz shell's working directory. Command lines use quoting
and globbing. Commands without a quartz alias use the same execution
path as `run`. Use the Bash subsystem for Bash
scripts and Bash-specific syntax such as pipelines or redirection.
An explicit executable path such as `./build.sh` follows its shebang.
Use `#!/bin/bash` or `#!/usr/bin/env bash` to select the Bash subsystem,
or `#!/bin/sh` or `#!/usr/bin/env sh` for the POSIX shell.
Use `(bash-check "./script.sh")` to check Bash syntax without running
the script. The Bash subsystem has its own environment and grammar.
Translation of complete Bash scripts into Scheme is still pending.

[quartz project index](https://github.com/quartz-os-org/quartz)
