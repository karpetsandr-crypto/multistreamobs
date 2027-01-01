package app.twitchsecond.remote;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.drawable.Drawable;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.VibrationEffect;
import android.os.Build;
import android.os.Vibrator;
import android.util.Base64;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.RenderProcessGoneDetail;
import android.webkit.WebChromeClient;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;

import app.twitchsecond.mobile.Mobile;

import com.google.zxing.integration.android.IntentIntegrator;
import com.google.zxing.integration.android.IntentResult;

import org.json.JSONObject;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Вкладки: пульт и статистика (локальная страница), чат и события Twitch, чат YouTube. */
public class MainActivity extends Activity {
    private WebView panel, twitch, youtube;
    private Button videoButton;
    private LinearLayout twitchPage, youtubePage;
    private SharedPreferences prefs;
    private String nick = "";
    private LinearLayout tabs;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        prefs = getSharedPreferences("pult", MODE_PRIVATE);
        nick = prefs.getString("nick", "");

        LinearLayout root = column();
        root.setFitsSystemWindows(true);
        root.setBackgroundColor(0xFF07060F);
        FrameLayout pages = new FrameLayout(this);
        root.addView(pages, new LinearLayout.LayoutParams(-1, 0, 1));

        // Локальная страница с доступом к Java. Внешние сайты в неё не загружаются.
        panel = web();
        panel.addJavascriptInterface(new Bridge(), "Android");
        panel.setWebViewClient(new SafeClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, String url) {
                return true;
            }
        });
        panel.setWebChromeClient(new WebChromeClient());
        panel.loadUrl("file:///android_asset/index.html");
        pages.addView(panel);

        twitchPage = column();
        LinearLayout twitchButtons = row(twitchPage);
        twitch = web();
        twitchPage.addView(twitch, new LinearLayout.LayoutParams(-1, 0, 1));
        button(twitchButtons, text(R.string.chat), v -> openTwitch("https://www.twitch.tv/popout/%s/chat?darkpopout"));
        button(twitchButtons, text(R.string.events),
                v -> openTwitch("https://dashboard.twitch.tv/popout/u/%s/stream-manager/activity-feed"));
        button(twitchButtons, text(R.string.sign_in), v -> twitch.loadUrl("https://www.twitch.tv/login"));
        button(twitchButtons, text(R.string.nick_button), v -> ask(text(R.string.nick_title), nick, this::setNick));
        pages.addView(twitchPage);

        youtubePage = column();
        LinearLayout youtubeButtons = row(youtubePage);
        youtube = web();
        youtubePage.addView(youtube, new LinearLayout.LayoutParams(-1, 0, 1));
        // Чат YouTube всегда тёмный: иначе на части телефонов получается белый текст на белом.
        youtube.setBackgroundColor(0xFF0F0F0F);
        youtube.setWebViewClient(new SafeClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                if (!url.contains("/live_chat")) return;
                view.evaluateJavascript("document.documentElement.setAttribute('dark','');"
                        + "document.body.style.background='#0f0f0f'", null);
            }
        });
        videoButton = button(youtubeButtons, text(R.string.video_button),
                v -> ask(text(R.string.video_title), prefs.getString("video", ""), this::setVideo));
        button(youtubeButtons, text(R.string.reload), v -> youtube.reload());
        pages.addView(youtubePage);

        // Навигация внизу, под большим пальцем.
        tabs = row(root);
        tabs.setBackgroundColor(0xFF100D22);
        tab(R.drawable.tab_control, text(R.string.tab_control), v -> showPanel("control"));
        tab(R.drawable.tab_stats, text(R.string.tab_stats), v -> showPanel("stats"));
        tab(R.drawable.tab_chat, "Twitch", v -> {
            show(twitchPage);
            if (twitch.getUrl() == null) openTwitch("https://www.twitch.tv/popout/%s/chat?darkpopout");
        });
        tab(R.drawable.tab_video, "YouTube", v -> {
            show(youtubePage);
            if (youtube.getUrl() == null) setVideo(prefs.getString("video", ""));
        });

        setContentView(root);
        // Уведомление показывает, что связь с OBS держится в фоне.
        if (Build.VERSION.SDK_INT >= 33) {
            requestPermissions(new String[]{"android.permission.POST_NOTIFICATIONS"}, 1);
        }
        show(panel);
        select(0);
    }

    private String text(int id) {
        return getString(id);
    }

    private void select(int index) {
        for (int i = 0; i < tabs.getChildCount(); i++) {
            Button b = (Button) tabs.getChildAt(i);
            b.setTextColor(i == index ? 0xFFE457FF : 0xFF9C96C4);
            Drawable icon = b.getCompoundDrawables()[1];
            if (icon != null) icon.mutate().setTint(i == index ? 0xFFE457FF : 0xFF9C96C4);
            b.setTypeface(null, i == index ? Typeface.BOLD : Typeface.NORMAL);
        }
    }

    private void showPanel(String tab) {
        show(panel);
        panel.evaluateJavascript("showTab('" + tab + "')", null);
    }

    private void show(View page) {
        for (View v : new View[]{panel, twitchPage, youtubePage}) {
            v.setVisibility(v == page ? View.VISIBLE : View.GONE);
        }
    }

    private void openTwitch(String format) {
        if (nick.isEmpty()) {
            ask(text(R.string.nick_title), "", value -> {
                setNick(value);
                if (!nick.isEmpty()) openTwitch(format);
            });
            return;
        }
        twitch.loadUrl(String.format(format, nick));
    }

    private void setNick(String value) {
        String clean = value.trim().toLowerCase();
        if (!clean.matches("[a-z0-9_]{2,25}")) return;
        nick = clean;
        prefs.edit().putString("nick", nick).apply();
    }

    // Значения из плагина применяются, только когда меняются: вписанное вручную не затирается каждую секунду.
    private void autoNick(String value) {
        if (value.equals(prefs.getString("autoNick", ""))) return;
        prefs.edit().putString("autoNick", value).apply();
        String before = nick;
        setNick(value);
        String open = twitch.getUrl();
        if (!nick.equals(before) && open != null && open.contains("/popout/")) {
            openTwitch("https://www.twitch.tv/popout/%s/chat?darkpopout");
        }
    }

    private void autoVideo(String link) {
        if (link.equals(prefs.getString("autoVideo", ""))) return;
        prefs.edit().putString("autoVideo", link).putString("video", link).apply();
        // Ещё не открывали вкладку YouTube — чат загрузится при первом открытии.
        if (youtube.getUrl() != null) setVideo(link);
    }

    private void setVideo(String link) {
        Matcher m = Pattern.compile("(?:v=|youtu\\.be/|/live/|/video/|^)([A-Za-z0-9_-]{11})(?:[?&/#]|$)")
                .matcher(link.trim());
        if (!m.find()) return;
        prefs.edit().putString("video", link.trim()).apply();
        videoButton.setText(link.equals(prefs.getString("autoVideo", "")) ? R.string.video_auto : R.string.video_button);
        youtube.loadUrl("https://www.youtube.com/live_chat?is_popout=1&dark_theme=1&v=" + Uri.encode(m.group(1)));
    }

    private interface Answer {
        void accept(String value);
    }

    private void ask(String title, String current, Answer answer) {
        EditText input = new EditText(this);
        input.setSingleLine(true);
        input.setText(current);
        new AlertDialog.Builder(this).setTitle(title).setView(input)
                .setPositiveButton("OK", (d, w) -> answer.accept(input.getText().toString()))
                .setNegativeButton(text(R.string.cancel), null).show();
    }

    private LinearLayout column() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    private LinearLayout row(ViewGroup parent) {
        LinearLayout layout = new LinearLayout(this);
        parent.addView(layout, new LinearLayout.LayoutParams(-1, -2));
        return layout;
    }

    private Button button(LinearLayout parent, String text, View.OnClickListener action) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setMaxLines(1);
        b.setBackgroundColor(0x00000000);
        b.setTextColor(0xFFEEEEEE);
        b.setOnClickListener(v -> {
            if (parent == tabs) select(parent.indexOfChild(v));
            action.onClick(v);
        });
        parent.addView(b, new LinearLayout.LayoutParams(0, -2, 1));
        return b;
    }

    /** Кнопка нижнего меню: значок над подписью. */
    private void tab(int icon, String text, View.OnClickListener action) {
        Button b = button(tabs, text, action);
        b.setCompoundDrawablesWithIntrinsicBounds(0, icon, 0, 0);
        b.setTextSize(12);
        // Без внутренних полей: иначе длинная подпись («Статистика») обрезается.
        b.setPadding(0, b.getPaddingTop(), 0, b.getPaddingBottom());
        b.setMinWidth(0);
        b.setMinimumWidth(0);
    }

    private boolean restarting;

    /** Android может выгрузить движок страниц при нехватке памяти: без этого приложение вылетает. */
    private class SafeClient extends WebViewClient {
        @Override
        public boolean onRenderProcessGone(WebView view, RenderProcessGoneDetail detail) {
            if (!restarting) {
                restarting = true;
                recreate();
            }
            return true;
        }
    }

    private WebView web() {
        WebView view = new WebView(this);
        WebSettings s = view.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        view.setWebViewClient(new SafeClient());
        CookieManager.getInstance().setAcceptThirdPartyCookies(view, true);
        return view;
    }

    /** QR из «Показать сведения о подключении» в OBS: obsws://адрес:порт/пароль. */
    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        IntentResult result = IntentIntegrator.parseActivityResult(requestCode, resultCode, data);
        if (result == null) {
            super.onActivityResult(requestCode, resultCode, data);
            return;
        }
        if (result.getContents() == null) return; // сканирование отменили
        Matcher m = Pattern.compile("^obsws://(\\[[^\\]/]+\\]|[^/]+):(\\d{1,5})(?:/(.*))?$").matcher(result.getContents().trim());
        if (!m.matches()) {
            panel.evaluateJavascript("badQr()", null);
            return;
        }
        String password = m.group(3) == null ? "" : m.group(3);
        panel.evaluateJavascript("fillQr(" + JSONObject.quote(m.group(1).replace("[", "").replace("]", "")) + "," + JSONObject.quote(m.group(2)) + ","
                + JSONObject.quote(password) + ")", null);
    }

    @Override
    public void onBackPressed() {
        for (WebView v : new WebView[]{twitch, youtube}) {
            if (v.isShown() && v.canGoBack()) {
                v.goBack();
                return;
            }
        }
        if (!panel.isShown()) {
            super.onBackPressed();
            return;
        }
        // Сначала шаг назад в мастере подключения, и только потом выход.
        panel.evaluateJavascript("goBack()", handled -> {
            if (!"true".equals(handled)) MainActivity.super.onBackPressed();
        });
    }

    @Override
    protected void onPause() {
        super.onPause();
        CookieManager.getInstance().flush();
    }

    private void keepAlive(boolean on) {
        Intent service = new Intent(this, KeepService.class);
        try {
            if (!on) stopService(service);
            else if (Build.VERSION.SDK_INT >= 26) startForegroundService(service);
            else startService(service);
        } catch (RuntimeException ignored) {
            // Из фона запускать службу нельзя; тогда она уже работает или не нужна.
        }
    }

    @Override
    protected void onDestroy() {
        if (isFinishing()) keepAlive(false);
        super.onDestroy();
    }

    /** Функции, доступные только локальной странице пульта. */
    private class Bridge {
        @JavascriptInterface
        public String auth(String password, String salt, String challenge) throws Exception {
            return sha(sha(password + salt) + challenge);
        }

        private String sha(String text) throws Exception {
            byte[] hash = MessageDigest.getInstance("SHA-256").digest(text.getBytes(StandardCharsets.UTF_8));
            return Base64.encodeToString(hash, Base64.NO_WRAP);
        }

        /** Запускает встроенный Tailscale и возвращает локальный порт, ведущий на OBS. */
        @JavascriptInterface
        public int startRemote(String pcName) {
            try {
                Mobile.setTarget(pcName);
                return (int) Mobile.start(getFilesDir().getAbsolutePath());
            } catch (Exception e) {
                return -1;
            }
        }

        @JavascriptInterface
        public String remoteStatus() {
            return Mobile.status();
        }

        @JavascriptInterface
        public void remoteLogin(String url) {
            if (url.startsWith("https://login.tailscale.com/")) {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
            }
        }

        @JavascriptInterface
        public void scanQr() {
            runOnUiThread(() -> new IntentIntegrator(MainActivity.this)
                    .setDesiredBarcodeFormats(IntentIntegrator.QR_CODE)
                    .setPrompt(getString(R.string.scan_prompt))
                    .setBeepEnabled(false)
                    .setOrientationLocked(false)
                    .initiateScan());
        }

        @JavascriptInterface
        public String lang() {
            return getString(R.string.lang);
        }

        @JavascriptInterface
        public String info() {
            String apk = getResources().getBoolean(R.bool.full_edition) ? "kohan-remote-full.apk" : "kohan-remote-lite.apk";
            return "{\"version\":\"" + getString(R.string.version) + "\",\"repo\":\"" + getString(R.string.repo)
                    + "\",\"apk\":\"" + apk + "\"}";
        }

        /** Открывает APK из своего репозитория: браузер скачает, Android предложит установить. */
        @JavascriptInterface
        public void download(String url) {
            if (url.startsWith("https://github.com/" + getString(R.string.repo) + "/releases/download/")) {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
            }
        }

        @JavascriptInterface
        public boolean full() {
            return getResources().getBoolean(R.bool.full_edition);
        }

        @JavascriptInterface
        @SuppressWarnings("deprecation")
        public void vibrate() {
            Vibrator v = (Vibrator) getSystemService(VIBRATOR_SERVICE);
            if (Build.VERSION.SDK_INT >= 26) {
                v.vibrate(VibrationEffect.createOneShot(900, VibrationEffect.DEFAULT_AMPLITUDE));
            } else {
                v.vibrate(900);
            }
        }

        @JavascriptInterface
        public void keep(boolean on) {
            runOnUiThread(() -> keepAlive(on));
        }

        @JavascriptInterface
        public void nick(String value) {
            runOnUiThread(() -> autoNick(value));
        }

        /** Плагин нашёл идущий эфир: чат YouTube переключается на него. */
        @JavascriptInterface
        public void youtube(String link) {
            runOnUiThread(() -> autoVideo(link));
        }
    }
}
