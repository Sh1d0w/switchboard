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

	SessionID string // the app session the request came with ("" for a personal token)
	Token     bool   // it came with a personal access token: never re-authenticated, never manages the account
	ReadOnly  bool   // a read-only personal token: nothing but GET
	// NeedsTOTP: an admin who hasn't set up a second factor yet. Until they do they have no
	// admin powers (Admin is false) and the apps ask them to set it up.
	NeedsTOTP bool
	// SetupCode: the caller holds the one-time setup code of a server nobody has claimed yet,
	// and asks one of the few routes it opens (restoring a backup onto the new server). The
	// code counts as re-authentication.
	SetupCode bool
}

// SetupAdmin is the principal of a request carrying a valid setup code, on the routes it
// opens (api.setupRoutes).
var SetupAdmin = &Principal{Name: "setup code", Admin: true, SetupCode: true}

func (p *Principal) reauthed(now time.Time) bool {
	return p.SetupCode || (!p.ReauthAt.IsZero() && now.Sub(p.ReauthAt) <= ReauthWindow)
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
