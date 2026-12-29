package local.sand.engine;
import local.retrodroid.host.HostState;

import android.media.AudioAttributes;
import android.media.SoundPool;
import android.util.Log;
import java.io.*;
import java.util.*;
import java.util.zip.*;

// Effects and music share IDs supplied by the guest's media registry.
final class SoundBank implements AutoCloseable {
    private final File cache;
    private final ZipFile zip;
    private final Music music;
    private final Map<String,ZipEntry> entries=new HashMap<>();
    private final Map<Integer,ZipEntry> names=new HashMap<>();
    private final Map<Integer,Integer> loaded=new HashMap<>();
    private final Set<Integer> ready=new HashSet<>();
    private final Map<Integer,float[]> waiting=new HashMap<>();
    private final Map<Integer,ArrayDeque<Integer>> streams=new HashMap<>();
    private SoundPool pool;
    private final HostState audioState=new HostState();
    private int plays,misses;
    SoundBank(File cache,ZipFile zip,boolean diagnostic) {
        this.cache=cache;
        this.zip=zip;
        for(Enumeration<? extends ZipEntry> it=zip.entries();it.hasMoreElements();) {
            ZipEntry entry=it.nextElement();
            if(entry.getName().startsWith("sandstorm/sandstorm/sfx/") && entry.getName().endsWith(".ogg"))
                entries.put(stem(entry.getName()),entry);
        }
        music=new Music(zip,diagnostic);
    }
    private static String stem(String key) {
        key=key.substring(Math.max(key.lastIndexOf('/'),key.lastIndexOf('\\'))+1);
        int dot=key.lastIndexOf('.');
        return (dot<0 ? key : key.substring(0,dot)).toLowerCase(Locale.ROOT);
    }
    private void open() {
        if(pool!=null) return;
        pool=new SoundPool.Builder().setMaxStreams(16).setAudioAttributes(
            new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build()).build();
        pool.setOnLoadCompleteListener(this::onLoaded);
    }
    private synchronized void onLoaded(SoundPool source,int sample,int status) {
        if(source!=pool || !loaded.containsValue(sample)) return;
        if(status!=0) {
            waiting.remove(sample);
            Log.w("SandEngine","sound decode failed "+status);
            return;
        }
        ready.add(sample);
        float[] request=waiting.remove(sample);
        if(request!=null) play((int)request[0],sample,request[1],request[2]);
    }
    private int load(int id) {
        if(loaded.containsKey(id)) return loaded.get(id);
        ZipEntry entry=names.get(id);
        if(entry==null || entry.getSize()<=0 || entry.getSize()>2000000) return 0;
        open();
        File temp=null;
        try {
            temp=File.createTempFile("effect",".ogg",cache);
            try(InputStream in=zip.getInputStream(entry); OutputStream out=new FileOutputStream(temp)) {
                byte[] chunk=new byte[16384];
                for(int n;(n=in.read(chunk))!=-1;) out.write(chunk,0,n);
            }
            int sample=pool.load(temp.getAbsolutePath(),1);
            if(sample!=0) loaded.put(id,sample);
            return sample;
        } catch(IOException e) {
            Log.w("SandEngine","cannot read effect",e);
            return 0;
        } finally {
            if(temp!=null && !temp.delete()) Log.w("SandEngine","could not remove effect cache");
        }
    }
    private void play(int id,int sample,float volume,float rate) {
        if(sample==0 || audioState.paused()) return;
        if(!ready.contains(sample)) {waiting.put(sample,new float[]{id,volume,rate});return;}
        float gain=Math.min(1,Math.max(0,volume));
        ArrayDeque<Integer> active=streams.computeIfAbsent(id,k->new ArrayDeque<>());
        if(active.size()==2) pool.stop(active.removeFirst());
        int stream=pool.play(sample,gain,gain,1,0,Math.min(2,Math.max(0.5f,rate)));
        if(stream!=0) active.add(stream);
        if(plays++<5) Log.i("SandEngine","effect id="+id+" stream="+stream+" gain="+gain);
    }
    private void stop(int id) {
        waiting.remove(loaded.get(id));
        ArrayDeque<Integer> active=streams.remove(id);
        if(active!=null) for(int stream:active) pool.stop(stream);
    }
    // Activity and in-game pause can overlap. Resume only when both clear.
    private void updatePause(boolean changed) {
        if(!changed) return;
        boolean nowPaused=audioState.paused();
        music.setPaused(nowPaused);
        if(nowPaused) {
            waiting.clear(); // don't replay an effect that finished decoding while hidden
            if(pool!=null) pool.autoPause();
        } else if(pool!=null) pool.autoResume();
        Log.i("SandEngine","effects paused="+nowPaused);
    }
    synchronized void setBackground(boolean hidden) {
        updatePause(audioState.background(hidden));
    }
    synchronized int event(int op,int id,String key,float volume,float rate) {
        switch(op) {
            case 1:
                if(key==null) break;
                ZipEntry entry=entries.get(stem(key));
                if(entry!=null) names.put(id,entry);
                else if(misses++<3) Log.w("SandEngine","effect missing "+stem(key));
                break;
            case 2: load(id);break;
            case 3: play(id,load(id),volume,rate);break;
            case 4: stop(id);break;
            case 5:
                if(id==-1) music.stop(-1);
                waiting.clear();
                for(int i:new ArrayList<>(streams.keySet())) stop(i);
                break;
            case 6:
                if(id==-1) music.stop(-1);
                releaseEffects();
                break;
            case 7: open();break;
            case 8: return ready.contains(loaded.get(id)) ? 1 : 0;
            case 9:
                stop(id);
                Integer sample=loaded.remove(id);
                if(sample!=null) {ready.remove(sample);pool.unload(sample);}
                break;
            case 10: updatePause(audioState.gamePause(true));break;
            case 11: updatePause(audioState.gamePause(false));break;
            case 12: music.play(id,names.get(id),volume,rate>0);break;
            case 13: music.stop(id);break;
            case 14: return music.isPlaying(id) ? 1 : 0;
            case 15: music.setVolume(volume);break;
            case 16: music.suspend(id,true);break;
            case 17: music.suspend(id,false);break;
        }
        return 0;
    }
    private void releaseEffects() {
        if(pool!=null) {
            Log.i("SandEngine","effects registered="+names.size()+" decoded="+ready.size());
            pool.release();
            pool=null;
        }
        streams.clear();
        ready.clear();
        waiting.clear();
        loaded.clear();
    }
    @Override public synchronized void close() {
        music.close();
        releaseEffects();
    }
}
