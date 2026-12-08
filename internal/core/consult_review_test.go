package core

import (
	"context"
	"errors"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

// After a restart, a consult working on a machine whose asker has no runtime here (it had
// failed, was stopped, or was done) waits for the machine's report: kept while the machine
// says its container runs, ended once it doesn't.
func TestRestoreKeepsARemoteConsultForItsMachine(t *testing.T) {
	e, opus, agent, rt, machine, _ := remoteConsultSetup(t)
	consultEndWait.setFor(t, 100*time.Millisecond)
	c := launched(t, e, agent, opus, rt)
	e.dropRuntime(c.ID)
	e.dropRuntime(agent.ID) // (restore recreates only live chats' runtimes)
	_ = e.st.SetThreadStatus(agent.ID, "error")

	threads, _ := e.st.Threads("")
	e.restoreConsults(threads)
	time.Sleep(50 * time.Millisecond)
	if cur, _ := e.st.Thread(c.ID); cur.Consult != consultWorking {
		t.Fatalf("ended at restore: %q", cur.Consult)
	}
	if e.guestOf(agent.ID, c.ID) == nil {
		t.Fatal("not taken back")
	}
	e.machinePolled(machine, []string{agent.ID}) // its container still runs there
	e.sweepGuests(nil)
	time.Sleep(50 * time.Millisecond)
	if cur, _ := e.st.Thread(c.ID); cur.Consult != consultWorking {
		t.Fatal("ended while its machine says its container runs")
	}
	e.machinePolled(machine, nil) // and now it doesn't
	e.sweepGuests(nil)
	waitUntil(t, "its end", func() bool { return e.consultRec(c.ID).Outcome != "" })
	if rec := e.consultRec(c.ID); rec.Outcome != outcomeFailed || !strings.Contains(rec.Why, "stopped") {
		t.Errorf("%+v", rec)
	}
}

// L4, L5: a consult asked to start just before a restart is asked again if its runner never
// called in (its runner starts one per consult); an end a crash cut short after its chat's end
// is finished (its record, the chats told).
func TestRestoreFinishesWhatARestartCut(t *testing.T) {
	e, opus, agent, rt, _, _ := remoteConsultSetup(t)
	consultEndWait.setFor(t, 100*time.Millisecond)
	c, err := askAt(t, e, agent, opus)
	if err != nil {
		t.Fatal(err)
	}
	if !e.launchConsult(c.ID, "the summary", "") {
		t.Fatal("not launched")
	}
	waitUntil(t, "consult_start", func() bool { return controlCount(rt, "consult_start", c.ID) == 1 })
	rt.dropConsultCommands(c.ID) // (the restart lost it)
	e.dropRuntime(c.ID)
	threads, _ := e.st.Threads("")
	e.restoreConsults(threads)
	if n := controlCount(rt, "consult_start", c.ID); n != 1 {
		t.Errorf("asked again %d times", n)
	}
	e.restoreConsults(threads) // (queued already: not twice)
	if n := controlCount(rt, "consult_start", c.ID); n != 1 {
		t.Errorf("queued %d times", n)
	}

	c2 := launched(t, e, agent, opus, rt)
	if err := e.st.EndConsult(c2.ID, agent.ID, "stopped"); err != nil { // (the crash came here)
		t.Fatal(err)
	}
	threads, _ = e.st.Threads("")
	e.restoreConsults(threads)
	waitUntil(t, "its end finished", func() bool { return e.consultRec(c2.ID).Outcome != "" })
	if rec := e.consultRec(c2.ID); rec.Outcome != outcomeCancelled || !strings.Contains(rec.Why, "restarted") {
		t.Errorf("%+v", rec)
	}
	if fr := freedEvents(t, e, c2.ID); len(fr) == 0 {
		t.Error("its chat wasn't told")
	}
}

// An archived (finished) chat's container isn't reclaimed while a consult works in it.
func TestArchivedAskerKeptForItsConsult(t *testing.T) {
	e, _, lead, _ := consultSetup(t)
	asker := &store.Thread{ProjectID: lead.ProjectID, ParentID: lead.ID, Kind: "sub", Role: "dev", ModelID: lead.ModelID, Archived: true, DoneBy: "user"}
	if err := e.st.CreateThread(asker); err != nil {
		t.Fatal(err)
	}
	c := &store.Thread{ProjectID: lead.ProjectID, ParentID: asker.ID, Kind: "sub", Role: "consult", ModelID: lead.ModelID, Consult: consultWorking}
	if err := e.st.CreateThread(c); err != nil {
		t.Fatal(err)
	}
	e.reclaimIfFinished(asker.ID)
	if cur, _ := e.st.Thread(asker.ID); cur.Disk != "" {
		t.Fatalf("reclaimed under its consult: %q", cur.Disk)
	}
	_ = e.st.SetThreadField(c.ID, "consult", consultEnded)
	e.reclaimIfFinished(asker.ID)
	if cur, _ := e.st.Thread(asker.ID); cur.Disk != diskFreed {
		t.Errorf("not reclaimed once its consult ended: %q", cur.Disk)
	}
}

// Mark done ends a chat's consults only once nothing refuses it; then the chat isn't told
// (as for the user's Stop: nothing for it to act on).
func TestMarkDoneEndsConsultsOnlyWhenItGoesThrough(t *testing.T) {
	e, opus, _, agent := consultSetup(t)
	c, err := askAt(t, e, agent, opus)
	if err != nil {
		t.Fatal(err)
	}
	worker := &store.Thread{ProjectID: agent.ProjectID, ParentID: agent.ID, Kind: "sub", Role: "dev", ModelID: agent.ModelID, Status: "running"}
	if err := e.st.CreateThread(worker); err != nil {
		t.Fatal(err)
	}
	_, err = e.MarkDone(context.Background(), agent.ID, "user", true)
	var ref *DoneRefusal
	if !errors.As(err, &ref) || !strings.Contains(ref.Reason, "still working") {
		t.Fatalf("not refused: %v", err)
	}
	if cur, _ := e.st.Thread(c.ID); cur.Consult == consultEnded {
		t.Fatal("a refused Mark done ended its consult")
	}
	_ = e.st.SetThreadStatus(worker.ID, "idle")
	_, _ = e.st.TakeMail(agent.ID, 50, false)
	if _, err := e.MarkDone(context.Background(), agent.ID, "user", true); err != nil {
		t.Fatal(err)
	}
	if cur, _ := e.st.Thread(c.ID); cur.Consult != consultEnded {
		t.Fatalf("done: %q", cur.Consult)
	}
	if rec := e.consultRec(c.ID); rec.Why != whyAskerDone {
		t.Errorf("%+v", rec)
	}
	ms, _ := e.st.TakeMail(agent.ID, 50, false)
	for _, m := range ms {
		if strings.Contains(m.Body, c.ID) {
			t.Errorf("the chat marked done was told: %s", m.Body)
		}
	}
}

// A consult isn't idle while a consult of its own works, or its report waits for it.
func TestIdleConsultWaitsForItsOwnConsult(t *testing.T) {
	e, opus, agent, rt, _, _ := remoteConsultSetup(t)
	consultEndWait.setFor(t, 100*time.Millisecond)
	c := launched(t, e, agent, opus, rt)
	consultIdleEnd.setFor(t, 0)
	g := e.guestOf(agent.ID, c.ID)
	g.mu.Lock()
	g.lastWork = time.Now().Add(-time.Minute)
	g.mu.Unlock()
	_ = e.st.DropMail(c.ID)
	k := &store.Thread{ProjectID: c.ProjectID, ParentID: c.ID, Kind: "sub", Role: "consult", ModelID: c.ModelID, Consult: consultWorking}
	if err := e.st.CreateThread(k); err != nil {
		t.Fatal(err)
	}
	e.sweepGuests(nil)
	time.Sleep(100 * time.Millisecond)
	if cur, _ := e.st.Thread(c.ID); cur.Consult != consultWorking {
		t.Fatal("ended while its own consult works")
	}
	_ = e.st.SetThreadField(k.ID, "consult", consultEnded)
	e.updateConsult(k.ID, func(r *consultRecord) { r.Asker, r.Report = c.ID, 1 })
	e.sweepGuests(nil)
	time.Sleep(100 * time.Millisecond)
	if cur, _ := e.st.Thread(c.ID); cur.Consult != consultWorking {
		t.Fatal("ended with its consult's report unacknowledged")
	}
	e.updateConsult(k.ID, func(r *consultRecord) { r.Acked = true })
	e.sweepGuests(nil)
	waitUntil(t, "its end", func() bool { return e.consultRec(c.ID).Outcome != "" })
}

// L3: an end not confirmed for a consult whose chat was deleted since is confirmed by its
// runner's answer (nothing keeps asking).
func TestUnconfirmedEndOfADeletedConsult(t *testing.T) {
	e, opus, agent, rt, _, _ := remoteConsultSetup(t)
	consultEndWait.setFor(t, 100*time.Millisecond)
	c := launched(t, e, agent, opus, rt)
	_ = e.EndConsult(c.ID) // (no answer: not confirmed)
	if _, ok := e.consultOpenEnds.Load(c.ID); !ok {
		t.Fatal("confirmed")
	}
	if err := e.DeleteChat(c.ID); err != nil {
		t.Fatal(err)
	}
	e.consultState(rt, c.ID, "ended", "", 0) // its runner, late
	if _, ok := e.consultOpenEnds.Load(c.ID); ok {
		t.Error("still asked to end")
	}
}

// N4: a consult's runner saying hello hears 410 Gone only when its chat is gone (it exits on
// that); the store failing for a moment is 503 (asked again).
func TestConsultHelloGoneOnlyWhenItIs(t *testing.T) {
	e, opus, agent, rt, _, configs := remoteConsultSetup(t)
	c := launched(t, e, agent, opus, rt)
	g := e.guestOf(agent.ID, c.ID)
	hello := func() int {
		w := httptest.NewRecorder()
		g.ctl.ServeHTTP(w, httptest.NewRequest("GET", "/hello", nil))
		return w.Code
	}
	e.consultSeams = &consultSeams{config: configs.add, lookup: func(string) (*store.Thread, error) { return nil, errors.New("database is locked") }}
	if code := hello(); code != http.StatusServiceUnavailable {
		t.Errorf("a store error: %d", code)
	}
	e.consultSeams = &consultSeams{config: configs.add, lookup: func(string) (*store.Thread, error) { return nil, store.ErrNotFound }}
	if code := hello(); code != http.StatusGone {
		t.Errorf("its chat gone: %d", code)
	}
}
