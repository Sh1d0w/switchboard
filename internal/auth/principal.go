package auth

import (
	"context"
	"time"
)

// Principal is who a request acts for.
type Principal struct {
	UserID   string // empty for the legacy principal
	Name     string
	Admin    bool
	ReauthAt time.Time // the last password or identity-provider prompt in this session
	// Legacy is the caller of a server without accounts: anyone who reaches it, as before
	// accounts existed. It may do everything, re-authentication included.
	Legacy bool
}

// LegacyAdmin is the principal of every request to a server without accounts.
var LegacyAdmin = &Principal{Name: "admin", Admin: true, Legacy: true}

func (p *Principal) reauthed(now time.Time) bool {
	return p.Legacy || (!p.ReauthAt.IsZero() && now.Sub(p.ReauthAt) <= ReauthWindow)
}

type ctxKey struct{}

// With returns ctx carrying p.
func With(ctx context.Context, p *Principal) context.Context {
	return context.WithValue(ctx, ctxKey{}, p)
}

// From returns the principal ctx carries, or nil.
func From(ctx context.Context) *Principal {
	p, _ := ctx.Value(ctxKey{}).(*Principal)
	return p
}
