package local.sand.engine;

import java.util.Arrays;

// Android pointer IDs are sparse. Give each one a dense guest slot until UP.
// All methods run under this queue's monitor. No waiting on EGL in the UI path.
final class TouchQueue {
    private static final int DOWN=1<<24, MOVE=2<<24, UP=3<<24;
    private final int[] events=new int[256];
    private final int[] ids=new int[32], position=new int[32], delivered=new int[32];
    private int head, size, active, moves;
    private int echoes;

    TouchQueue() { Arrays.fill(ids,-1); }

    private int slot(int id) {
        for(int bits=active;bits!=0;bits&=bits-1) {
            int i=Integer.numberOfTrailingZeros(bits);
            if(ids[i]==id) return i;
        }
        return -1;
    }
    private void add(int word) {
        events[(head+size)%events.length]=word;
        size++;
    }
    // Coalesce consecutive moves only. A down or up is an ordering barrier.
    private void flushMoves() {
        for(int bits=moves;bits!=0;bits&=bits-1) {
            if(size==events.length) { cancel(); return; }
            add(MOVE|position[Integer.numberOfTrailingZeros(bits)]);
        }
        moves=0;
    }
    synchronized void offer(int key) {
        flushMoves();
        if(size<events.length) add(key);
    }
    synchronized void point(int type,int id,int x,int y,boolean first) {
        if(first && active!=0) cancel();
        if(type!=2) flushMoves();
        if(type!=2 && size==events.length) cancel();
        int i=slot(id);
        if(type==1) {
            if(i>=0 || active==-1) return;
            i=Integer.numberOfTrailingZeros(~active);
            ids[i]=id;
            active|=1<<i;
        } else if(i<0) return;
        int p=(i<<19)|(x<<9)|y;
        if(type==2 && position[i]==p) return;
        position[i]=p;
        if(type==1) add(DOWN|p);
        else if(type==2) moves|=1<<i;
        else {
            active&=~(1<<i);
            add(UP|p);
        }
    }
    synchronized int poll() {
        if(size==0) flushMoves();
        if(size==0) return 0;
        int word=events[head];
        head=(head+1)%events.length;
        size--;
        if(word>0) {
            int i=(word>>>19)&31;
            delivered[i]=(word>>>24)==3 ? 0 : word;
            if((word>>>24)==1) echoes|=1<<i;
            else echoes&=~(1<<i);
        }
        return word;
    }
    // Some gameswf buttons need one move in the frame after a still press.
    // Never replay across an UP, cancellation, or an actual move.
    synchronized void nextFrame() {
        if(size==0) moves|=echoes&active;
        echoes=0;
    }
    synchronized void clear() {
        head=size=active=moves=echoes=0;
        Arrays.fill(delivered,0);
    }
    // Discard stale presses, but always release every slot the guest actually saw.
    // Repeated cancellation before the renderer polls must retain these releases.
    synchronized void cancel() {
        head=size=active=moves=echoes=0;
        for(int word:delivered) if(word!=0) add(UP|(word&0xffffff));
    }
}
