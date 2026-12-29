package local.sand.engine;

import android.app.Activity;
import local.retrodroid.host.DisplayLayout;
import local.retrodroid.host.HostState;
import android.os.Bundle;
import android.util.Log;
import android.widget.TextView;
import android.view.*;
import android.widget.FrameLayout;
import java.io.*;
import java.security.MessageDigest;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

public final class Engine extends Activity {
    static { System.loadLibrary("sand"); }
    private native String runEngine(byte[] image, Surface surface, boolean diagnostic, String saveRoot,int width,int height,boolean msaa,boolean anisotropic);
    private final TouchQueue queue=new TouchQueue();
    private FrameGate gate;
    private TextView monitor, fps;
    private int gameW=800, gameH=480, pixelW, pixelH;
    private boolean chinese, hd, nativePixels, msaa, anisotropic;
    // A dark backing keeps the names legible against the desert.
    private byte[] portraitLabels() {
        if(!chinese) return null;
        String[] names={"推土机","瑞安","福克斯","文德特","琼斯","杰克逊","阿布·巴哈"};
        android.graphics.Bitmap bmp=android.graphics.Bitmap.createBitmap(64,12*names.length,android.graphics.Bitmap.Config.ARGB_8888);
        android.graphics.Canvas canvas=new android.graphics.Canvas(bmp);
        android.graphics.Paint paint=new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
        paint.setTextAlign(android.graphics.Paint.Align.CENTER);
        paint.setColor(0xffffffff);
        paint.setTextSize(10.5f);
        paint.setFakeBoldText(true);
        float center=6-(paint.ascent()+paint.descent())*.5f;
        for(int i=0;i<names.length;i++) {
            float w=paint.measureText(names[i])/2+2;
            paint.setColor(0xd0000000);
            canvas.drawRect(32-w,i*12,32+w,i*12+12,paint);
            paint.setColor(0xffffffff);
            canvas.drawText(names[i],32,center+12*i,paint);
        }
        int[] pixels=new int[64*bmp.getHeight()];
        bmp.getPixels(pixels,0,64,0,0,64,bmp.getHeight());
        bmp.recycle();
        byte[] rgba=new byte[4*pixels.length];
        for(int i=0;i<pixels.length;i++){
            rgba[4*i]=rgba[4*i+1]=rgba[4*i+2]=(byte)pixels[i];
            rgba[4*i+3]=(byte)(pixels[i]>>>24);
        }
        return rgba;
    }
    private volatile boolean memoryFast=true;

    private static byte[] readExtra(InputStream in) throws IOException {
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        byte[] buf=new byte[8192];
        for(int n;(n=in.read(buf))!=-1;) out.write(buf,0,n);
        return out.toByteArray();
    }
    private int dp(int value) {return Math.round(value*getResources().getDisplayMetrics().density);}
    private volatile boolean filter=true, visible;
    private void toggleMonitor() {
        visible=!visible;
        monitor.setVisibility(visible ? View.VISIBLE : View.GONE);
    }
    private int nextFrame() {
        boolean tick=gate!=null && !paused && !surfaceLost && gate.awaitTick();
        queue.nextFrame();
        return (tick?1:0)|(filter?2:0)|(memoryFast?4:0);
    }
    private void report(String line) {
        if(BuildProfile.RELEASE) return;
        if(fps!=null) runOnUiThread(()->{
            int end=line.indexOf(" FPS");
            if(end>0) fps.setText(line.substring(0,end+4));
            monitor.setText(line);
        });
    }
    private volatile boolean stop, paused, surfaceLost;
    private boolean sentPause;
    // UI callbacks publish replacement windows. Only the render thread
    // touches EGL, and only after pausing the guest at a frame boundary.
    private native boolean rebindWindow(long renderer, Surface target);
    private Surface pendingSurface;
    private int bindFailures;
    private boolean running;
    private boolean isBenchmark() {
        return getPackageName().equals("local.sand.bench") || getPackageName().equals("local.sand.jitbench");
    }
    @Override public boolean onKeyDown(int code,KeyEvent event) {
        if(BuildProfile.RELEASE) return super.onKeyDown(code,event);
        if(gate!=null && code==KeyEvent.KEYCODE_F9) {
            if(event.getRepeatCount()==0) memoryFast=!memoryFast;
            return true;
        }
        if(gate!=null && code>=KeyEvent.KEYCODE_F6 && code<=KeyEvent.KEYCODE_F8) {
            if(event.getRepeatCount()==0) {
                if(code==KeyEvent.KEYCODE_F6) toggleMonitor();
                if(code==KeyEvent.KEYCODE_F7) gate.toggle();
                if(code==KeyEvent.KEYCODE_F8) filter=!filter;
            }
            return true;
        }
        if((code==KeyEvent.KEYCODE_F6 || code==KeyEvent.KEYCODE_F7 || code==KeyEvent.KEYCODE_F8)
                && isBenchmark()) {
            if(event.getRepeatCount()==0) queue.offer(code==KeyEvent.KEYCODE_F6 ? -7 : code==KeyEvent.KEYCODE_F7 ? -6 : -5);
            return true;
        }
        if(code==KeyEvent.KEYCODE_F9) {
            if(event.getRepeatCount()==0) queue.offer(-4);
            return true;
        }
        return super.onKeyDown(code,event);
    }
    private synchronized int poll(long renderer) {
        if(stop) return -1;
        if(!HostState.ready(!paused,!surfaceLost,stop) && !sentPause) {
            int release=queue.poll();
            if(release!=0) return release;
            sentPause=true;
            sounds.setBackground(true);
            return -2;
        }
        if(paused) return 0;
        if(surfaceLost) {
            if(pendingSurface==null || !pendingSurface.isValid()) return 0;
            if(!rebindWindow(renderer,pendingSurface)) {
                // The paused render loop sleeps 40 ms between polls. Let the
                // replacement window settle without blocking the UI thread.
                if(++bindFailures<50) return 0;
                Log.e("SandEngine","Window unavailable after 50 attempts, restarting engine");
                // Keep the replacement for launchIfReady after shutdown.
                stop=true;
                return -1;
            }
            pendingSurface=null;
            surfaceLost=false;
        }
        if(sentPause) {
            sentPause=false;
            sounds.setBackground(false);
            return -3;
        }
        return queue.poll();
    }
    @Override protected void onPause() {
        if(gate!=null) gate.pause();
        synchronized(this) { queue.cancel(); paused=true; }
        super.onPause();
    }
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if(!focused) queue.cancel();
    }
    @Override protected void onResume() {
        super.onResume(); paused=false;
        if(gate!=null) gate.resume();
    }
    @Override protected void onDestroy() {
        Log.i("SandEngine","Activity destroyed config="+isChangingConfigurations()+" finishing="+isFinishing());
        synchronized(this) { pendingSurface=null; stop=true; }
        super.onDestroy();
    }
    private boolean touch(View v, MotionEvent e) {
        int action=e.getActionMasked();
        if(action==MotionEvent.ACTION_CANCEL) {queue.cancel(); return true;}
        if(paused || surfaceLost || stop || v.getWidth()==0 || v.getHeight()==0) return true;
        int type=switch(action) {
            case MotionEvent.ACTION_DOWN,MotionEvent.ACTION_POINTER_DOWN -> 1;
            case MotionEvent.ACTION_MOVE -> 2;
            case MotionEvent.ACTION_UP,MotionEvent.ACTION_POINTER_UP -> 3;
            default -> 0;
        };
        if(type==0) return false;
        synchronized(queue) {
            for(int i=0;i<e.getPointerCount();++i) {
                if(type!=2 && i!=e.getActionIndex()) continue;
                int x=Math.min(gameW-1,Math.max(0,(int)(e.getX(i)*gameW/v.getWidth())));
                int y=Math.min(gameH-1,Math.max(0,(int)(e.getY(i)*gameH/v.getHeight())));
                queue.point(type,e.getPointerId(i),x,y,action==MotionEvent.ACTION_DOWN);
            }
        }
        return true;
    }
    private ZipFile data;
    private SoundBank sounds;
    private int sound(int op,int id,String key,float volume,float rate) {
        return sounds.event(op,id,key,volume,rate);
    }
    private static final String ROOT="sandstorm/sandstorm/";
    private static final String APK="e45c3d2d314eaaecc26596cc126ad741951f38b3a9f3b741bd2c790561696506";
    private static final String ZIP="c415f6fb90ebd8121d6c2cfeaf3701306edaca1cccce17b22196a82bbc73e93e";

    private ZipFile checked(String name,String expected) throws Exception {
        File file=new File(getCacheDir(),name);
        if(!file.exists() && (getPackageName().equals("local.sand.phone60") ||
                getPackageName().equals("local.sand.preview60"))) {
            File tmp=File.createTempFile("input-", ".tmp",getCacheDir());
            try {
                try(InputStream in=getAssets().open(name,android.content.res.AssetManager.ACCESS_STREAMING);
                    OutputStream out=new FileOutputStream(tmp)) {
                    byte[] buf=new byte[131072];
                    int n;
                    while((n=in.read(buf))!=-1) out.write(buf,0,n);
                }
                if(!tmp.renameTo(file)) throw new IOException("cannot prepare "+name);
            } finally {
                if(tmp.exists() && !tmp.delete()) Log.w("SandEngine","input temp remains");
            }
        }
        MessageDigest digest=MessageDigest.getInstance("SHA-256");
        try (InputStream in=new FileInputStream(file)) {
            byte[] buf=new byte[131072];
            int n;
            while((n=in.read(buf))!=-1) digest.update(buf,0,n);
        }
        StringBuilder actual=new StringBuilder();
        for(byte b:digest.digest()) actual.append(String.format("%02x",b & 255));
        if(!actual.toString().equals(expected)) throw new IOException("wrong input "+name);
        return new ZipFile(file);
    }

    private static byte[] read(ZipFile zip,String key) throws IOException {
        ZipEntry e=zip.getEntry(key);
        if(e==null || e.isDirectory()) return null;
        long size=e.getSize();
        if(size<0 || size>33554432) throw new IOException("invalid entry length");
        byte[] bytes=new byte[(int)size];
        try(DataInputStream in=new DataInputStream(zip.getInputStream(e))) {
            local.retrodroid.host.HostFiles.exact(in,bytes,0,bytes.length,null);
        }
        return bytes;
    }

    // Keys are relative to the single read-only data root. No host paths.
    private byte[] asset(String key) {
        if(key.isEmpty() || key.startsWith("/") || key.contains("..") || key.indexOf('\\')>=0) return null;
        try {
            if(chinese) {
                if(key.endsWith(".ttf")) Log.i("SandEngine","font "+key);
                if(key.equals("ATROX.ttf")) try(InputStream in=getAssets().open("zh.ttf")) {
                    return readExtra(in);
                }
                if(key.equals("data_common.pak") || key.equals("data_scenes.pak")) {
                    byte[] bytes=read(data,ROOT+key);
                    String overlay=key.equals("data_common.pak") ? "zh.bin" : "zh-scenes.bin";
                    try(DataInputStream in=new DataInputStream(new java.io.BufferedInputStream(getAssets().open(overlay)))) {
                        int size=in.readInt(),total=in.readInt();
                        if(size!=bytes.length || total<=0 || total>size+1048576) return bytes;
                        byte[] result=new byte[total];
                        for(int at=0;at<total;) {
                            int src=in.readInt(),count=in.readInt();
                            if(count<=0 || count>total-at || src < -1 || (src!=-1 && src>size-count))
                                return bytes;
                            if(src==-1) in.readFully(result,at,count);
                            else System.arraycopy(bytes,src,result,at,count);
                            at+=count;
                        }
                        if(in.read()!=-1) return bytes;
                        Log.i("SandEngine","Chinese text loaded "+key);
                        return result;
                    }
                }
            }
            return read(data,ROOT+key);
        }
        catch(IOException e) {Log.e("SandEngine","read failed",e);return null;}
    }

    private boolean option(String name,boolean fallback) {
        return BuildProfile.RELEASE ? fallback : getIntent().getBooleanExtra(name,fallback);
    }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        TextView status=new TextView(this);
        status.setPadding(40,40,40,40);
        status.setText(BuildProfile.RELEASE ? getTitle() : getTitle()+"   /   正在检查本地输入");
        FrameLayout root=new FrameLayout(this);
        SurfaceView canvas=new SurfaceView(this);
        canvas.setVisibility(View.INVISIBLE);
        canvas.setOnTouchListener(this::touch);
        root.addView(canvas,new FrameLayout.LayoutParams(800,480,Gravity.CENTER));
        root.addView(status);
        if(getPackageName().equals("local.sand.phone60") || getPackageName().equals("local.sand.preview60")) {
            gate=new FrameGate();
            // Choose the standard profile on every launch, including upgrades.
            chinese=!option("original",false);
            msaa=option("msaa",true);
            anisotropic=option("anisotropic",true);
            nativePixels=option("nativePixels",false) && !option("classic",false);
            hd=option("hd",true) && !option("classic",false);
            WindowManager.LayoutParams attrs=getWindow().getAttributes();
            attrs.layoutInDisplayCutoutMode=android.os.Build.VERSION.SDK_INT>=30 ?
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS :
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(attrs);
            if(!BuildProfile.RELEASE) {
                android.widget.LinearLayout hud=new android.widget.LinearLayout(this);
                android.graphics.drawable.GradientDrawable pill=new android.graphics.drawable.GradientDrawable();
                pill.setColor(0xb0131b24);
                pill.setCornerRadius(dp(16));
                hud.setBackground(pill);
                hud.setPadding(dp(9),dp(4),dp(9),dp(4));
                fps=new TextView(this);
                fps.setMinWidth(dp(59));
                fps.setText("— FPS");
                fps.setTextSize(12);
                fps.setTextColor(0xff81f5c3);
                fps.setTypeface(android.graphics.Typeface.MONOSPACE);
                android.widget.TextClock clock=new android.widget.TextClock(this);
                clock.setFormat12Hour("HH:mm");
                clock.setFormat24Hour("HH:mm");
                clock.setTextColor(0xfff6f8ff);
                clock.setTextSize(12);
                clock.setTypeface(android.graphics.Typeface.MONOSPACE);
                clock.setPadding(dp(10),0,0,0);
                hud.addView(fps);
                hud.addView(clock);
                FrameLayout.LayoutParams corner=new FrameLayout.LayoutParams(-2,-2,Gravity.TOP|Gravity.LEFT);
                corner.topMargin=corner.rightMargin=dp(7);
                root.addView(hud,corner);
                // Keep the draggable monitor between pause and the objective.
                root.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->{
                    int margin=Math.round((r-l)*0.125f);
                    if(margin!=corner.leftMargin) {
                        corner.leftMargin=margin;
                        hud.setLayoutParams(corner);
                    }
                });
                hud.setOnTouchListener(new View.OnTouchListener(){
                    final int slop=ViewConfiguration.get(Engine.this).getScaledTouchSlop();
                    float x,y,startX,startY;
                    boolean moved;
                    public boolean onTouch(View v,MotionEvent e) {
                        switch(e.getActionMasked()) {
                            case MotionEvent.ACTION_DOWN:
                                x=e.getRawX(); y=e.getRawY();
                                startX=v.getX(); startY=v.getY(); moved=false;
                                break;
                            case MotionEvent.ACTION_MOVE:
                                float dx=e.getRawX()-x,dy=e.getRawY()-y;
                                if(!moved && Math.hypot(dx,dy)<slop) break;
                                moved=true;
                                WindowInsets insets=root.getRootWindowInsets();
                                DisplayCutout cut=insets==null?null:insets.getDisplayCutout();
                                int left=cut==null?0:cut.getSafeInsetLeft();
                                int bottom=cut==null?0:cut.getSafeInsetBottom();
                                v.setX(Math.max(left,Math.min(root.getWidth()-v.getWidth()-corner.rightMargin,startX+dx)));
                                v.setY(Math.max(corner.topMargin,Math.min(root.getHeight()-v.getHeight()-bottom,startY+dy)));
                                break;
                        }
                        return true;
                    }
                });
                monitor=new TextView(this);
                monitor.setTextSize(10);
                monitor.setTextColor(0xffffffff);
                monitor.setBackgroundColor(0xcc14202b);
                monitor.setPadding(12,6,12,6);
                monitor.setText("采样中…");
                monitor.setVisibility(View.GONE);
                FrameLayout.LayoutParams panel=new FrameLayout.LayoutParams(-2,-2,Gravity.TOP|Gravity.END);
                panel.topMargin=Math.round(40*getResources().getDisplayMetrics().density);
                root.addView(monitor,panel);
                root.setOnApplyWindowInsetsListener((v,insets)->{
                    DisplayCutout cut=insets.getDisplayCutout();
                    int top=cut==null?0:cut.getSafeInsetTop(),right=cut==null?0:cut.getSafeInsetRight();
                    corner.topMargin=dp(7)+top;
                    corner.rightMargin=dp(7)+right;
                    panel.topMargin=dp(40)+top;
                    panel.rightMargin=right;
                    hud.setLayoutParams(corner);
                    monitor.setLayoutParams(panel);
                    return insets;
                });
                root.setOnLongClickListener(v->{toggleMonitor();return true;});
            }


        }
        root.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->{
            if(r<=l || b<=t) return;
            if(canvas.getVisibility()!=View.VISIBLE) {
                if(gate!=null && !option("classic",false)) {
                    float aspect=Math.max(800f/480,Math.min(20f/9,(float)(r-l)/(b-t)));
                    gameW=Math.min(1024,Math.round(480*aspect));
                    gameH=Math.round(gameW/aspect);
                }
                pixelW=hd?Math.round(gameW*1.5f):gameW;
                pixelH=hd?Math.round(gameH*1.5f):gameH;
                if(nativePixels) {
                    float fit=DisplayLayout.scale(r-l,b-t,gameW,gameH);
                    pixelW=Math.round(gameW*fit);
                    pixelH=Math.round(gameH*fit);
                    if(Math.abs(pixelW-(r-l))<=2 && Math.abs(pixelH-(b-t))<=2) {
                        pixelW=r-l; pixelH=b-t;
                    }
                }
                Log.i("SandEngine","viewport "+gameW+"x"+gameH+" pixels "+pixelW+"x"+pixelH);
                canvas.getHolder().setFixedSize(pixelW,pixelH);
                canvas.setVisibility(View.VISIBLE);
            }
            float scale=DisplayLayout.scale(r-l,b-t,gameW,gameH);
            int width=Math.round(gameW*scale),height=Math.round(gameH*scale);
            if(nativePixels && pixelW<=r-l && pixelH<=b-t && Math.abs(width-pixelW)<=2 && Math.abs(height-pixelH)<=2) {
                width=pixelW; height=pixelH;
            }
            ViewGroup.LayoutParams current=canvas.getLayoutParams();
            if(current.width!=width || current.height!=height)
                canvas.setLayoutParams(new FrameLayout.LayoutParams(width,height,Gravity.CENTER));
        });
        canvas.getHolder().addCallback(new SurfaceHolder.Callback(){
            boolean started;
            public void surfaceCreated(SurfaceHolder holder) {}
            public void surfaceChanged(SurfaceHolder holder,int format,int width,int height) {
                if(!started && width==pixelW && height==pixelH) {
                    started=true;
                    synchronized(Engine.this) {
                        pendingSurface=holder.getSurface();
                        bindFailures=0;
                        launchIfReady(status);
                    }
                }
            }
            public void surfaceDestroyed(SurfaceHolder holder) {
                started=false;
                synchronized(Engine.this) {
                    pendingSurface=null;
                    queue.cancel();
                    surfaceLost=true;
                }
            }
        });
        setContentView(root);
        if(android.os.Build.VERSION.SDK_INT>=30) root.post(()->{
            WindowInsetsController bars=root.getWindowInsetsController();
            if(bars!=null) {
                bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                bars.hide(WindowInsets.Type.systemBars());
            }
        });
    }

    private void launchIfReady(TextView status) {
        // A replacement surface can arrive while the previous engine still
        // owns its EGL context, sound bank and exclusive save writer.
        if(running || pendingSurface==null) return;
        Surface surface=pendingSurface;
        pendingSurface=null;
        running=true;
        queue.clear();
        stop=false;
        surfaceLost=false;
        sentPause=false;
        status.setText(BuildProfile.RELEASE ? getTitle() : getTitle()+"   /   正在检查本地输入");
        status.setVisibility(View.VISIBLE);
        boolean diagnostic=option("diagnostic",false);
        new Thread(()->{
            String result;
            try(ZipFile apk=checked("source.bin",APK); ZipFile zip=checked("data.bin",ZIP);
                SoundBank bank=new SoundBank(getCacheDir(),zip,isBenchmark())) {
                sounds=bank;
                data=zip;
                byte[] lib=read(apk,"lib/armeabi/libsandstorm.so");
                if(lib==null || lib.length!=6965992) throw new IOException("wrong image");
                if(stop || surfaceLost) result="surface stopped before startup";
                else {
                    runOnUiThread(()->status.setVisibility(View.GONE));
                    result=runEngine(lib,surface,diagnostic,getFilesDir().getAbsolutePath(),gameW,gameH,msaa,anisotropic);
                }
            } catch(Exception e) {
                result="FAIL "+e;
            } finally { data=null; sounds=null; }
            final String message=result;
            Log.i("SandEngine","RESULT "+message);
            runOnUiThread(()->{
                running=false;
                if(pendingSurface!=null) launchIfReady(status);
                else if(!stop && message.startsWith("FAIL")) {
                    status.setText(message);
                    status.setVisibility(View.VISIBLE);
                }
            });
        },"ARM32-Lab").start();
    }
}
