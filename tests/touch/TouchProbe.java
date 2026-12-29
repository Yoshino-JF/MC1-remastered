package local.sand.touchtest;

import android.app.Instrumentation;
import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.ViewGroup;
import android.view.MotionEvent;
import android.view.View;
import java.lang.reflect.Method;
import static android.view.MotionEvent.*;

// Run against the actual APK's input and JNI polling boundary, without loading a save.
public final class TouchProbe extends Instrumentation {
    private Object engine;
    private Method touch, poll;
    private View view;
    private boolean scene;
    @Override public void onCreate(Bundle args) {
        scene=args!=null && "scene".equals(args.getString("mode"));
        start();
    }
    @Override public void onStart() {
        if(scene) {launchScene(); return;}
        Bundle result=new Bundle();
        runOnMainSync(()->{
            try {
                Class<?> c=getTargetContext().getClassLoader().loadClass("local.sand.engine.Engine");
                engine=c.getConstructor().newInstance();
                touch=c.getDeclaredMethod("touch",View.class,MotionEvent.class);
                poll=c.getDeclaredMethod("poll",long.class);
                touch.setAccessible(true);
                poll.setAccessible(true);
                view=new View(getTargetContext());
                view.layout(0,0,800,480);
                check();
                result.putString("touch","PASS");
            } catch(Throwable e) {
                result.putString("touch","FAIL "+android.util.Log.getStackTraceString(e));
            }
        });
        finish("PASS".equals(result.getString("touch"))?-1:0,result);
    }
    // Emulator preview only. F10 supplies a complete two-finger gesture to
    // the actual SurfaceView. F12 ends this instrumentation session.
    private void launchScene() {
        Activity screen=startActivitySync(new Intent().setClassName(getTargetContext(),"local.sand.engine.Engine")
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        runOnMainSync(()->{
            ViewGroup content=screen.findViewById(android.R.id.content);
            view=((ViewGroup)content.getChildAt(0)).getChildAt(0);
            view.setFocusableInTouchMode(true);
            view.requestFocus();
            view.setOnKeyListener((v,key,event)->{
                if(event.getAction()!=KeyEvent.ACTION_DOWN || event.getRepeatCount()!=0) return false;
                if(key==KeyEvent.KEYCODE_F12) {finish(-1,new Bundle()); return true;}
                if(key!=KeyEvent.KEYCODE_F10) return false;
                for(int step=0;step<=19;step++){
                    final int i=step;
                    v.postDelayed(()->{
                        try {
                            if(i==0) send(ACTION_DOWN,9,140);
                            else if(i==1) send(ACTION_MOVE,9,200);
                            else if(i==2) send(ACTION_POINTER_DOWN|(1<<ACTION_POINTER_INDEX_SHIFT),9,200,23,470);
                            else if(i==3) send(ACTION_POINTER_UP,9,200,23,470);
                            else if(i<19) send(ACTION_MOVE,23,470+(i-3)*15);
                            else {
                                send(ACTION_UP,23,695);
                                android.util.Log.i("TouchProbe","replay complete");
                            }
                        } catch(Exception e) {throw new AssertionError(e);}
                    },i*40L);
                }
                return true;
            });
            android.util.Log.i("TouchProbe","ready");
        });
    }
    private void send(int action,int... points) throws Exception {
        int n=points.length/2;
        PointerProperties[] ids=new PointerProperties[n];
        PointerCoords[] coords=new PointerCoords[n];
        for(int i=0;i<n;i++){
            ids[i]=new PointerProperties();
            ids[i].id=points[2*i];
            ids[i].toolType=TOOL_TYPE_FINGER;
            coords[i]=new PointerCoords();
            coords[i].x=points[2*i+1]*view.getWidth()/800f;
            coords[i].y=(scene ? (ids[i].id==9 ? 358 : 220) : 310)*view.getHeight()/480f;
        }
        MotionEvent e=MotionEvent.obtain(1,2,action,n,ids,coords,0,0,1,1,0,0,
                android.view.InputDevice.SOURCE_TOUCHSCREEN,0);
        try {
            if(scene) {
                if(!view.dispatchTouchEvent(e)) throw new AssertionError("unhandled gesture");
            } else touch.invoke(engine,view,e);
        } finally {e.recycle();}
    }
    private int read() throws Exception {return (int)poll.invoke(engine,0L);}
    private void expect(int type,int slot,int x) throws Exception {
        int word=read();
        if(word!=((type<<24)|(slot<<19)|(x<<9)|310)) throw new AssertionError(
            "expected type/slot/x "+type+"/"+slot+"/"+x+" got "+(word>>>24)+"/"+((word>>>19)&31)+"/"+((word>>>9)&1023));
    }
    private void empty() throws Exception {if(read()!=0) throw new AssertionError("pending input");}
    private void stick(int action,int x,int y,int width,int height) throws Exception {
        MotionEvent e=MotionEvent.obtain(1,2,action,(x+.5f)*view.getWidth()/width,
                (y+.5f)*view.getHeight()/height,0);
        try {touch.invoke(engine,view,e);} finally {e.recycle();}
        int kind=action==ACTION_DOWN?1:action==ACTION_MOVE?2:3;
        int actual=read();
        if(actual!=((kind<<24)|(x<<9)|y))
            throw new AssertionError("stick "+x+","+y+" got "+actual);
        empty();
    }
    private void check() throws Exception {
        Method frame=engine.getClass().getDeclaredMethod("nextFrame");
        frame.setAccessible(true);
        send(ACTION_DOWN,18,540); expect(1,0,540); empty();
        frame.invoke(engine); expect(2,0,540); empty();
        frame.invoke(engine); empty();
        send(ACTION_UP,18,540);expect(3,0,540);empty();
        send(ACTION_DOWN,18,540);expect(1,0,540);
        send(ACTION_MOVE,18,580);frame.invoke(engine);expect(2,0,580);empty();
        send(ACTION_CANCEL,18,580);frame.invoke(engine);expect(3,0,580);empty();
        send(ACTION_DOWN,12,160);expect(1,0,160);
        send(ACTION_UP,12,160);frame.invoke(engine);expect(3,0,160);empty();
        for(int first:new int[]{120,640}) {
            int other=760-first;
            send(ACTION_DOWN,9,first);
            send(ACTION_POINTER_DOWN|(1<<ACTION_POINTER_INDEX_SHIFT),9,first,23,other);
            expect(1,0,first); expect(1,1,other);
            send(ACTION_POINTER_UP,9,first,23,other);
            send(ACTION_MOVE,23,other+20);
            send(ACTION_UP,23,other+20);
            expect(3,0,first); expect(2,1,other+20); expect(3,1,other+20); empty();
        }
        send(ACTION_DOWN,5,150);
        send(ACTION_POINTER_DOWN,6,620,5,150);
        expect(1,0,150); expect(1,1,620);
        for(int i=1;i<=500;i++) send(ACTION_MOVE,6,620+i%100,5,150);
        send(ACTION_MOVE,5,150,6,680);
        expect(2,1,680); empty();
        send(ACTION_CANCEL,6,680);
        expect(3,0,150); expect(3,1,680); empty();
        send(ACTION_DOWN,7,170); expect(1,0,170);
        engine.getClass().getMethod("onWindowFocusChanged",boolean.class).invoke(engine,false);
        expect(3,0,170);
        send(ACTION_UP,7,170); empty();
        send(ACTION_DOWN,7,170); expect(1,0,170);
        for(int i=0;i<400;i++){
            send(ACTION_POINTER_DOWN|(1<<ACTION_POINTER_INDEX_SHIFT),7,170,21,650);
            send(ACTION_POINTER_UP|(1<<ACTION_POINTER_INDEX_SHIFT),7,170,21,650);
        }
        send(ACTION_UP,7,170);
        int active=1;
        for(int word;(word=read())!=0;){
            int bit=1<<((word>>>19)&31);
            active=(word>>>24)==1 ? active|bit : active&~bit;
        }
        if(active!=0) throw new AssertionError("stuck after queue pressure");
        // 20:9 at both ends of the packed 10-bit X range.
        java.lang.reflect.Field w=engine.getClass().getDeclaredField("gameW");
        java.lang.reflect.Field h=engine.getClass().getDeclaredField("gameH");
        w.setAccessible(true); h.setAccessible(true);
        w.setInt(engine,1024); h.setInt(engine,461);
        view.layout(0,0,1600,720);
        send(ACTION_DOWN,4,0);
        send(ACTION_POINTER_DOWN|(1<<ACTION_POINTER_INDEX_SHIFT),4,0,8,800);
        if(read()!=((1<<24)|297) || read()!=((1<<24)|(1<<19)|(1023<<9)|297))
            throw new AssertionError("wide touch endpoints");
        send(ACTION_CANCEL,4,0,8,800);
        if(read()!=((3<<24)|297) || read()!=((3<<24)|(1<<19)|(1023<<9)|297))
            throw new AssertionError("wide cancel");
        empty();
        for(int[] layout:new int[][]{{854,480,1280,720},{1024,471,1280,589},{1024,461,1600,720}}) {
            int width=layout[0],height=layout[1];
            w.setInt(engine,width); h.setInt(engine,height);
            view.layout(0,0,layout[2],layout[3]);
            int x=width==854?136:163,y=361;
            for(int dx=-1;dx<=1;dx++) for(int dy=-1;dy<=1;dy++) {
                if(dx==0 && dy==0) continue;
                stick(ACTION_DOWN,x,y,width,height);
                for(int i=1;i<=64;i++) {
                    frame.invoke(engine);
                    stick(ACTION_MOVE,x+dx*i,y+dy*i,width,height);
                }
                stick(ACTION_UP,x+dx*64,y+dy*64,width,height);
                frame.invoke(engine);
                empty();
            }
        }
    }
}
