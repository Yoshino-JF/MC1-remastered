package local.sand.lab;

import android.app.Activity;
import android.content.res.AssetManager;
import android.os.Bundle;
import android.util.Log;
import android.widget.TextView;

public final class Probe extends Activity {
    static { System.loadLibrary("sand"); }
    private static native String runTest(boolean thumb, AssetManager assets, int mode);

    private String checkModes(boolean thumb) {
        for(int mode=0;mode<=2;mode++) {
            String result = runTest(thumb, getAssets(), mode);
            if (!"PASS".equals(result)) return "mode " + mode + " " + result;
        }
        return "PASS";
    }

    // Called synchronously from the emulated JNI guest, once per render size.
    private static int aspect(int width, int height) {
        return height > 0 ? 1000 * width / height : -1;
    }

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        TextView status = new TextView(this);
        status.setPadding(48, 64, 48, 64);
        status.setTextSize(18);
        status.setText("RetroDroid   /   GLES 1.1\n正在验证图形、资源读取和 JNI 生命周期…");
        setContentView(status);
        new Thread(() -> {
            String arm = checkModes(false);
            String thumb = checkModes(true);
            Log.i("SandLab", "ARM " + arm + " | Thumb " + thumb);
            runOnUiThread(() -> status.setText("RetroDroid   /   GLES 1.1\n\nARM    " + arm +
                "\nThumb    " + thumb + "\n\n测试内容\n贴图、颜色、光照和矩阵\n顶点与索引缓冲、像素读回" +
                "\n只读资源和 Java 回调\n暂停、恢复和退出\n\n仅运行自制样例"));
        }).start();
    }
}
