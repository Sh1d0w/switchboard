package cli

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"strconv"
	"sync"

	"switchboard/internal/core"
)

// events is the --json view of the release commands (`release fetch`, `server update`): NDJSON
// on stdout, one event per line, in the shapes of the setup protocol (DESIGN section 3,
// docs/site/reference/setup-protocol.md): first {"type":"hello","schema":1,"swbctl":…,
// "command":…}, then progress {"type":"progress","id":"download","done":…,"total":…}, one
// result, and {"type":"done"} or {"type":"error","message":…,"code":…}. A reader ignores types
// and fields it doesn't know. Nothing else is written to stdout; stderr is free text.
// (M4's internal/ui/jsonui writes the same lines for the setup; this is the small part the
// release commands need, until they share it.)
type events struct {
	mu  sync.Mutex
	out io.Writer // nil: not --json (every method does nothing)
}

// emit writes one event: its type, then the fields in the order given (name, value, …).
func (e *events) emit(typ string, kv ...any) {
	if e == nil || e.out == nil {
		return
	}
	var b bytes.Buffer
	b.WriteString(`{"type":`)
	t, _ := json.Marshal(typ)
	b.Write(t)
	for i := 0; i+1 < len(kv); i += 2 {
		k, _ := json.Marshal(fmt.Sprint(kv[i]))
		v, err := json.Marshal(kv[i+1])
		if err != nil {
			v = []byte("null")
		}
		b.WriteByte(',')
		b.Write(k)
		b.WriteByte(':')
		b.Write(v)
	}
	b.WriteString("}\n")
	e.mu.Lock()
	defer e.mu.Unlock()
	_, _ = e.out.Write(b.Bytes())
}

func (e *events) hello(command string) {
	e.emit("hello", "schema", core.SetupSchema, "swbctl", core.Build, "command", command)
}

// fail ends a --json run with an error event; the error still ends swbctl with exit 1 (and its
// stderr line).
func (e *events) fail(err error) error {
	if err == nil {
		return nil
	}
	code := ExitFailed
	if _, ok := err.(*usageError); ok {
		code = ExitUsage
	}
	e.emit("error", "message", err.Error(), "code", code)
	return err
}

// progress reports bytes of id (download, upload), at most every 200 ms (release's reader
// throttles) and at the end.
func (e *events) progress(id string) func(done, total int64) {
	return func(done, total int64) { e.emit("progress", "id", id, "done", done, "total", total) }
}

// jsonFlags reads --json and --schema N off args (anywhere) and returns the rest. A schema this
// swbctl doesn't speak is a usage error.
func jsonFlags(args []string) (json bool, rest []string, err error) {
	for i := 0; i < len(args); i++ {
		switch a := args[i]; a {
		case "--json", "-json":
			json = true
		case "--schema", "-schema":
			if i+1 >= len(args) {
				return false, nil, usagef("--schema needs a number")
			}
			i++
			if n, err := strconv.Atoi(args[i]); err != nil || n != core.SetupSchema {
				return false, nil, usagef("this swbctl speaks schema %d of the --json protocol, not %s", core.SetupSchema, args[i])
			}
		default:
			rest = append(rest, a)
		}
	}
	return json, rest, nil
}
