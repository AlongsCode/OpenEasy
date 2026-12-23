package org.alongscode.media;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ImageDecoder;
import android.net.Uri;
import com.google.zxing.BinaryBitmap;
import com.google.zxing.DecodeHintType;
import com.google.zxing.RGBLuminanceSource;
import com.google.zxing.ReaderException;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;
import java.io.IOException;
import java.io.InputStream;
import java.util.Collections;
import org.alongscode.edk.*;
import org.alongscode.openeasy.EasyAndroid;

@易类型(slot = 1, name = "影像图片", description = "从相机或系统文件选择器取得的图片。")
public final class Photo {
    private final Uri uri;
    private final int width, height;

    public Photo() {
        uri = null;
        width = height = 0;
    }

    Photo(Uri source) throws IOException {
        uri = source;
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        try (InputStream input = EasyAndroid.getContext().getContentResolver().openInputStream(uri)) {
            if (input != null) BitmapFactory.decodeStream(input, null, options);
        }
        width = options.outWidth;
        height = options.outHeight;
        if (width <= 0 || height <= 0) throw new IOException("无法读取图片");
    }

    @易属性(slot = 8, name = "地址")
    public String address() { return uri == null ? "" : uri.toString(); }

    @易属性(slot = 9, name = "宽度")
    public int width() { return width; }

    @易属性(slot = 10, name = "高度")
    public int height() { return height; }

    Bitmap decode() throws IOException {
        if (uri == null) throw new IllegalStateException("请先拍照或选择图片");
        ImageDecoder.Source source = ImageDecoder.createSource(EasyAndroid.getContext().getContentResolver(), uri);
        return ImageDecoder.decodeBitmap(source, (decoder, info, src) -> {
            decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
            int longer = Math.max(info.getSize().getWidth(), info.getSize().getHeight());
            decoder.setTargetSampleSize(Math.max(1, (int) Math.ceil(longer / 1600.0)));
        });
    }

    @易命令(slot = 11, name = "识别二维码", fallible = true,
          description = "返回图中的二维码内容。未选图片或未识别到二维码时返回错误。")
    public String readQr() throws IOException {
        Bitmap bitmap = decode();
        try {
            int w = bitmap.getWidth(), h = bitmap.getHeight();
            int[] pixels = new int[w * h];
            bitmap.getPixels(pixels, 0, w, 0, 0, w, h);
            BinaryBitmap input = new BinaryBitmap(new HybridBinarizer(new RGBLuminanceSource(w, h, pixels)));
            return new QRCodeReader().decode(input, Collections.singletonMap(DecodeHintType.TRY_HARDER, true)).getText();
        } catch (ReaderException e) {
            throw new IllegalArgumentException("图片中没有可识别的二维码", e);
        } finally {
            bitmap.recycle();
        }
    }
}
