// Package auth decides who may call what. Every client route declares a Perm when it is
// registered (internal/api), and one check runs before its handler: the caller's principal
// against the route's level, on the project the route's resource belongs to.
//
// Levels follow docs/site/concepts/access-decisions.md: Viewer, Member and Maintainer are
// roles in a project; Admin runs the server. The Owner role proposed there is Admin plus a
// recent re-authentication (Reauth), for the operations that hand over the whole server.
package auth

import (
	"fmt"
	"time"
)

// Level is what a route needs.
type Level uint8

const (
	Open       Level = iota // no sign-in: health, the version part of whoami, signing in
	User                    // any signed-in person; what it returns is limited to their projects
	Viewer                  // reads a project
	Member                  // works in a project's chats
	Maintainer              // runs a project: settings, secrets, approvals, deletions
	Admin                   // runs the server
)

var levelNames = [...]string{"open", "user", "viewer", "member", "maintainer", "admin"}

func (l Level) String() string {
	if int(l) < len(levelNames) {
		return levelNames[l]
	}
	return fmt.Sprintf("level(%d)", l)
}

// On says what a route's {id} names, so the check can find the project it belongs to.
type On uint8

const (
	Server     On = iota // no project: server-wide, or a list filtered to the caller's projects
	Project              // {id} is a project
	Thread               // {id} is a chat
	Artifact             // {id} is an artifact
	Inbox                // {id} is an inbox item
	Automation           // {id} is an automation
	Schedule             // {id} is a schedule (the automations' older routes)
	Spawn                // {id} is a pending spawn
	Blob                 // {sha} is a blob: readable through any project that refers to it
	Body                 // the project is named in the request body: the handler checks it
)

var onNames = [...]string{"server", "project", "thread", "artifact", "inbox", "automation", "schedule", "spawn", "blob", "body"}

func (o On) String() string {
	if int(o) < len(onNames) {
		return onNames[o]
	}
	return fmt.Sprintf("on(%d)", o)
}

// Perm is a route's requirement.
type Perm struct {
	Level Level
	On    On
	Fresh bool // also needs a recent password or identity-provider prompt (Reauth)
	// Own: the caller's own account (password, second factor, sessions, tokens): only from
	// an app session, never with a personal token.
	Own bool
	// Log: changes through this route are audited even though it needs no maintainer
	// (creating a project).
	Log bool
}

// On makes the requirement "l on the project o names".
func (l Level) On(o On) Perm { return Perm{Level: l, On: o} }

// Reauth adds the need for a recent re-authentication.
func (p Perm) Reauth() Perm { p.Fresh = true; return p }

// Logged audits the route's changes (Log).
func (p Perm) Logged() Perm { p.Log = true; return p }

// Account marks a route that manages the caller's own account (Own).
func (p Perm) Account() Perm { p.Own = true; return p }

// Common requirements.
var (
	Public      = Perm{Level: Open}
	SignedIn    = User.On(Server)
	ServerAdmin = Admin.On(Server)
)

func (p Perm) String() string {
	if p.Level == Open {
		return "open"
	}
	s := p.Level.String() + " " + p.On.String()
	if p.Fresh {
		s += " reauth"
	}
	if p.Own {
		s += " own"
	}
	return s
}

// Audited says whether calls to a route are written to the audit log: every change that
// needs a maintainer or an admin, every answer to an inbox item (approvals), and everything
// that needs re-authentication.
func (p Perm) Audited(method string) bool {
	if p.Fresh {
		return true
	}
	return method != "GET" && method != "HEAD" && (p.Level >= Maintainer || p.On == Inbox || p.Own || p.Log)
}

// ReauthWindow is how long a re-authentication counts.
const ReauthWindow = 5 * time.Minute

// Decision is the outcome of a check.
type Decision uint8

const (
	Allow      Decision = iota
	NeedSignIn          // no principal: 401
	Deny                // signed in, not allowed: 403
	NeedReauth          // allowed once re-authenticated: 403 with reauth
)

// Check decides whether p may call a route that needs perm. role is the caller's role in
// the route's project (Open when none); it's asked only when it matters.
func Check(p *Principal, perm Perm, role func() Level, now time.Time) Decision {
	if perm.Level == Open {
		return Allow
	}
	if p == nil {
		return NeedSignIn
	}
	if p.Token && (perm.Own || perm.Fresh) { // a token can't prove who holds it
		return Deny
	}
	allowed := p.Admin || perm.Level == User ||
		(perm.Level <= Maintainer && role != nil && role() >= perm.Level)
	if !allowed {
		return Deny
	}
	if perm.Fresh && !p.reauthed(now) {
		return NeedReauth
	}
	return Allow
}
