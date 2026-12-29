package local.sand.engine;

import android.view.Choreographer;
import local.retrodroid.host.FramePacer;

// Consume the latest display tick only. A stalled UI must never stall rendering.
final class FrameGate implements Choreographer.FrameCallback {
    private static final long STEP=16_666_667L;
    private boolean running, synced=true, ready;
    private long due;
    synchronized void resume() {
        if(running) return;
        running=true;
        due=0;
        if(synced) Choreographer.getInstance().postFrameCallback(this);
    }
    synchronized void pause() {
        running=ready=false;
        Choreographer.getInstance().removeFrameCallback(this);
        notifyAll();
    }
    synchronized void toggle() {
        boolean active=running;
        pause();
        synced=!synced;
        if(active) resume();
    }
    @Override public synchronized void doFrame(long time) {
        if(!running || !synced) return;
        if(time+750_000>=due) {
            ready=true;
            due=FramePacer.nextDeadline(due,time,STEP,0);
            notifyAll();
        }
        Choreographer.getInstance().postFrameCallback(this);
    }
    synchronized boolean awaitTick() {
        if(!running || !synced) return false;
        if(!ready) {
            try { wait(24); }
            catch(InterruptedException e) { Thread.currentThread().interrupt(); return false; }
        }
        boolean ok=ready;
        ready=false;
        return ok;
    }
}
