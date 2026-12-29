package mt.probe;
import android.app.Instrumentation;
import android.os.Bundle;
import android.net.Uri;
import android.util.Log;
import org.videolan.libvlc.*;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import androidx.media3.datasource.*;
import androidx.media3.common.MediaItem;
import java.util.ArrayList;
public class Probe extends Instrumentation {
 public void onCreate(Bundle b){super.onCreate(b);start();}
 final String host="http://127.0.0.1:18181/";
 ExoPlayer tv;
 void log(String s){Log.i("MTProbe",s);}
 public void onStart(){
  Bundle result=new Bundle();
  try {
   ArrayList<String> opts=new ArrayList<>();opts.add("--vout=dummy");opts.add("--aout=dummy");
   LibVLC lib=new LibVLC(getTargetContext(),opts);
   MediaPlayer phone=new MediaPlayer(lib);
   Media m=new Media(lib,Uri.parse(host+"phone/start"));
   m.addOption(":http-reconnect");m.addOption(":http-user-agent=StremioOrigin/0.1 (Android; phone)");
   phone.setMedia(m);m.release();phone.play();
   runOnMainSync(()->{
     DefaultHttpDataSource.Factory http=new DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true);
     tv=new ExoPlayer.Builder(getTargetContext()).setMediaSourceFactory(new DefaultMediaSourceFactory(new DefaultDataSource.Factory(getTargetContext(),http))).build();
     tv.setMediaItem(MediaItem.fromUri(host+"tv/start"));tv.prepare();tv.play();
   });
   Thread.sleep(7000);
   log("before phone="+phone.getTime()+" duration="+phone.getLength());
   runOnMainSync(()->log("before tv="+tv.getCurrentPosition()+" duration="+tv.getDuration()));
   log("expire");
   Thread.sleep(2500);
   log("continuous phone="+phone.getTime()); phone.pause();
   runOnMainSync(()->{log("continuous tv="+tv.getCurrentPosition());tv.pause();});
   Thread.sleep(600);phone.play();runOnMainSync(()->tv.play());Thread.sleep(1800);
   log("resumed phone="+phone.getTime());runOnMainSync(()->log("resumed tv="+tv.getCurrentPosition()));
   phone.setTime(14000000L);runOnMainSync(()->tv.seekTo(14000000L));
   Thread.sleep(6000);
   log("seek phone="+phone.getTime()+" state="+phone.isPlaying());
   runOnMainSync(()->log("seek tv="+tv.getCurrentPosition()+" state="+tv.getPlaybackState()+" error="+(tv.getPlayerError()!=null)));
   log("reopening");
   Media next=new Media(lib,Uri.parse(host+"phone/start"));next.addOption(":http-reconnect");next.addOption(":start-time=14000");
   phone.stop();phone.setMedia(next);next.release();phone.play();
   runOnMainSync(()->{tv.setMediaItem(MediaItem.fromUri(host+"tv/start"),14000000L);tv.prepare();tv.play();});
   Thread.sleep(4500);
   log("reopen phone="+phone.getTime()+" state="+phone.isPlaying());
   runOnMainSync(()->{log("reopen tv state="+tv.getPlaybackState()+" error="+(tv.getPlayerError()!=null));tv.release();});
   phone.release();lib.release();log("done");
  } catch(Throwable e){Log.e("MTProbe","error",e);}
  finish(0,result);
 }
}