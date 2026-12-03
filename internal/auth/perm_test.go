package auth

import (
	"context"
	"testing"
	"time"
)

func TestCheck(t *testing.T) {
	now := time.Now()
	user := &Principal{UserID: "u1", Name: "lena"}
	admin := &Principal{UserID: "u2", Name: "mara", Admin: true}
	fresh := &Principal{UserID: "u3", Admin: true, ReauthAt: now.Add(-time.Minute)}
	stale := &Principal{UserID: "u4", Admin: true, ReauthAt: now.Add(-ReauthWindow - time.Second)}
	member := func() Level { return Member }
	cases := []struct {
		name string
		p    *Principal
		perm Perm
		role func() Level
		want Decision
	}{
		{"open needs nobody", nil, Public, nil, Allow},
		{"no principal", nil, SignedIn, nil, NeedSignIn},
		{"signed-in list", user, SignedIn, nil, Allow},
		{"admin route, user", user, ServerAdmin, member, Deny},
		{"admin route, admin", admin, ServerAdmin, nil, Allow},
		{"member route, member", user, Member.On(Thread), member, Allow},
		{"maintainer route, member", user, Maintainer.On(Project), member, Deny},
		{"viewer route, no role", user, Viewer.On(Project), func() Level { return Open }, Deny},
		{"project route, no resolver", user, Viewer.On(Project), nil, Deny},
		{"admin passes project routes", admin, Maintainer.On(Project), nil, Allow},
		{"reauth missing", admin, ServerAdmin.Reauth(), nil, NeedReauth},
		{"reauth fresh", fresh, ServerAdmin.Reauth(), nil, Allow},
		{"reauth stale", stale, ServerAdmin.Reauth(), nil, NeedReauth},
		{"denied before reauth", user, ServerAdmin.Reauth(), nil, Deny},
		{"legacy admin passes everything", LegacyAdmin, ServerAdmin.Reauth(), nil, Allow},
	}
	for _, c := range cases {
		if got := Check(c.p, c.perm, c.role, now); got != c.want {
			t.Errorf("%s: got %d, want %d", c.name, got, c.want)
		}
	}
}

func TestRoleAskedOnlyWhenNeeded(t *testing.T) {
	asked := false
	role := func() Level { asked = true; return Viewer }
	Check(&Principal{Admin: true}, Maintainer.On(Project), role, time.Now())
	Check(&Principal{}, SignedIn, role, time.Now())
	if asked {
		t.Fatal("the project role was looked up when it couldn't change the answer")
	}
}

func TestPermString(t *testing.T) {
	for perm, want := range map[Perm]string{
		Public:                          "open",
		SignedIn:                        "user server",
		Member.On(Thread):               "member thread",
		ServerAdmin.Reauth():            "admin server reauth",
		Maintainer.On(Body):             "maintainer body",
		Maintainer.On(Project).Reauth(): "maintainer project reauth",
	} {
		if got := perm.String(); got != want {
			t.Errorf("%+v: %q, want %q", perm, got, want)
		}
	}
}

func TestContext(t *testing.T) {
	if From(context.Background()) != nil {
		t.Fatal("empty context has a principal")
	}
	if From(With(context.Background(), LegacyAdmin)) != LegacyAdmin {
		t.Fatal("principal lost")
	}
}

func TestAudited(t *testing.T) {
	cases := []struct {
		perm   Perm
		method string
		want   bool
	}{
		{Maintainer.On(Project), "PUT", true},
		{Maintainer.On(Project), "GET", false},
		{ServerAdmin, "POST", true},
		{ServerAdmin, "GET", false},
		{ServerAdmin.Reauth(), "GET", true}, // an export
		{Member.On(Thread), "POST", false},
		{Member.On(Inbox), "POST", true}, // approvals
		{Viewer.On(Inbox), "GET", false},
		{SignedIn, "POST", false},
		{Public, "GET", false},
	}
	for _, c := range cases {
		if got := c.perm.Audited(c.method); got != c.want {
			t.Errorf("%s %s: %v, want %v", c.method, c.perm, got, c.want)
		}
	}
}
