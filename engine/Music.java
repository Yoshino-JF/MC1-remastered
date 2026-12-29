package local.sand.engine;

import android.media.AudioAttributes;
import android.media.MediaDataSource;
import android.media.MediaPlayer;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;
import java.io.DataInputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.Consumer;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

// The guest uses playMusic for both the score and concurrent spoken lines.
// Keep all MediaPlayer calls on their owning looper. Only the playback status
// is queried synchronously by the ARM renderer.
final class Music implements AutoCloseable {
    private static final String TAG="SandEngine";
    private final HandlerThread thread=new HandlerThread("SandMusic");
    private final Handler handler;
    private final ZipFile zip;
    private final boolean diagnostic;
    private final Map<Integer,Track> tracks=new HashMap<>();
    private final Set<Integer> playing=ConcurrentHashMap.newKeySet();
    private boolean paused,suspended;

    Music(ZipFile zip,boolean diagnostic) {
        this.zip=zip;
        this.diagnostic=diagnostic;
        thread.start();
        handler=new Handler(thread.getLooper());
    }

    // The validated archive contains compressed entries. Keep just the current
    // OGG in memory and provide random access without creating a cache file.
    private static final class Source extends MediaDataSource {
        private final byte[] bytes;
        Source(ZipFile zip,ZipEntry entry) throws IOException {
            long size=entry.getSize();
            if(size<=0 || size>2000000) throw new IOException("Invalid music size");
            bytes=new byte[(int)size];
            try(DataInputStream input=new DataInputStream(zip.getInputStream(entry))) {
                input.readFully(bytes);
            }
        }
        @Override public long getSize() { return bytes.length; }
        @Override public int readAt(long pos,byte[] dst,int offset,int count) {
            if(count==0) return 0;
            if(pos<0 || pos>=bytes.length) return -1;
            int n=Math.min(count,bytes.length-(int)pos);
            System.arraycopy(bytes,(int)pos,dst,offset,n);
            return n;
        }
        @Override public void close() {}
    }

    private final class Track {
        final int id;
        MediaPlayer player;
        boolean ready,loop,held;
        float gain;
        int starts;
        Track(int id) { this.id=id; }

        void load(ZipEntry entry) {
            if(diagnostic) Log.i(TAG,"music request id="+id+" key="+entry.getName());
            try {
                Source source=new Source(zip,entry);
                player=new MediaPlayer();
                player.setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build());
                player.setOnErrorListener((p,what,extra)->{
                    if(player==p) {
                        Log.w(TAG,"music decode failed id="+id+" error="+what+"/"+extra);
                        release();
                    }
                    return true;
                });
                player.setOnCompletionListener(p->{
                    if(player!=p) return;
                    if(diagnostic) Log.i(TAG,"music completed id="+id);
                    release();
                });
                player.setOnPreparedListener(p->{
                    if(player!=p) return;
                    ready=true;
                    update();
                });
                player.setDataSource(source);
                player.prepareAsync();
            } catch(IOException | RuntimeException e) {
                Log.w(TAG,"music load failed id="+id,e);
                release();
            }
        }

        void release() {
            if(!tracks.remove(id,this)) return;
            playing.remove(id);
            MediaPlayer old=player;
            player=null;
            ready=false;
            if(old!=null) old.release();
        }

        void update() {
            if(!ready) return;
            try {
                player.setVolume(gain,gain);
                player.setLooping(loop);
                if(paused || suspended || held) {
                    if(!playing.remove(id)) return;
                    player.pause();
                    if(diagnostic) Log.i(TAG,"music paused id="+id+" pos="+player.getCurrentPosition());
                } else if(!playing.contains(id)) {
                    player.start();
                    playing.add(id);
                    if(diagnostic) {
                        Log.i(TAG,"music started id="+id+" pos="+player.getCurrentPosition()
                                +" duration="+player.getDuration()+" loop="+loop+" gain="+gain);
                        int token=++starts;
                        handler.postDelayed(()->progress(token),1200);
                    }
                }
            } catch(IllegalStateException e) {
                Log.w(TAG,"music state failed id="+id,e);
                release();
            }
        }

        void progress(int token) {
            if(player==null || starts!=token || !playing.contains(id)) return;
            try {
                Log.i(TAG,"music progress id="+id+" pos="+player.getCurrentPosition()
                        +" active="+player.isPlaying());
            } catch(IllegalStateException e) {
                Log.w(TAG,"music state failed id="+id,e);
            }
        }
    }

    private static float volume(float value) {
        return Float.isFinite(value) ? Math.min(1,Math.max(0,value)) : 0;
    }

    void play(int id,ZipEntry entry,float value,boolean repeat) {
        handler.post(()->{
            if(id<0 || entry==null) {
                Log.w(TAG,"music missing id="+id);
                return;
            }
            Track t=tracks.computeIfAbsent(id,Track::new);
            t.gain=volume(value);
            t.loop=repeat;
            t.held=false;
            if(t.player==null) t.load(entry);
            else t.update();
        });
    }

    // A failed update can remove its own track.
    private void each(int id,Consumer<Track> action) {
        if(id==-1) new ArrayList<>(tracks.values()).forEach(action);
        else if(tracks.containsKey(id)) action.accept(tracks.get(id));
    }
    boolean isPlaying(int id) { return playing.contains(id); }
    void stop(int id) {
        handler.post(()->each(id,t->{
            if(diagnostic) Log.i(TAG,"music stopped id="+t.id);
            t.release();
        }));
    }
    void setVolume(float value) {
        handler.post(()->each(-1,t->{t.gain=volume(value);t.update();}));
    }
    void setPaused(boolean value) {
        handler.post(()->{paused=value;each(-1,Track::update);});
    }
    void suspend(int id,boolean value) {
        handler.post(()->{
            if(id==-1) suspended=value;
            each(id,t->{
                if(id!=-1) t.held=value;
                t.update();
            });
        });
    }
    @Override public void close() {
        handler.post(()->each(-1,Track::release));
        thread.quitSafely();
    }
}
