package org.alongscode.storage;

import android.annotation.TargetApi;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.net.Uri;
import android.os.Environment;
import android.provider.MediaStore;
import java.io.IOException;

// Keep Q-specific classes out of the Android 9 document-picker path.
@TargetApi(29)
final class Publisher {
    private Publisher() {}

    static String publish(Document input, String name, String type, boolean album) throws IOException {
        Uri collection;
        String folder;
        if (!album) {
            collection = MediaStore.Downloads.EXTERNAL_CONTENT_URI;
            folder = Environment.DIRECTORY_DOWNLOADS;
        } else if (type.startsWith("image/")) {
            collection = MediaStore.Images.Media.EXTERNAL_CONTENT_URI;
            folder = Environment.DIRECTORY_PICTURES;
        } else {
            collection = MediaStore.Video.Media.EXTERNAL_CONTENT_URI;
            folder = Environment.DIRECTORY_MOVIES;
        }

        ContentResolver resolver = Storage.resolver();
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
        values.put(MediaStore.MediaColumns.MIME_TYPE, type);
        values.put(MediaStore.MediaColumns.RELATIVE_PATH, folder);
        values.put(MediaStore.MediaColumns.IS_PENDING, 1);
        Uri dest = resolver.insert(collection, values);
        if (dest == null) throw new IOException("无法在公开目录创建文件");
        try {
            input.copyTo(dest.toString());
            values.clear();
            values.put(MediaStore.MediaColumns.IS_PENDING, 0);
            if (resolver.update(dest, values, null, null) != 1) throw new IOException("无法发布文件");
            return dest.toString();
        } catch (IOException | RuntimeException failure) {
            try {
                resolver.delete(dest, null, null);
            } catch (RuntimeException cleanup) {
                failure.addSuppressed(cleanup);
            }
            throw failure;
        }
    }
}
