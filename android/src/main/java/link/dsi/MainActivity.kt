package link.dsi

import android.os.Build
import android.os.IBinder
import android.content.*
import link.dsi.HostService.State
import android.os.Bundle
import android.content.pm.PackageManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts.*
import androidx.compose.foundation.*
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import java.net.*
import kotlin.concurrent.thread

class MainActivity : ComponentActivity() {
    private val arabic get() = resources.configuration.locales[0].language == "ar"
    private fun t(en: String, ar: String) = if (arabic) ar else en
    private var status by mutableStateOf("")
    private var count by mutableIntStateOf(0)
    private var active by mutableStateOf(false)
    private var acknowledged by mutableStateOf(false)
    private var addresses by mutableStateOf(listOf<Inet4Address>())
    private var selected by mutableIntStateOf(0)
    private var service by mutableStateOf<HostService?>(null)
    private var bound = false
    private val connection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName, binder: IBinder) {
            service = (binder as HostService.Local).instance
        }
        override fun onServiceDisconnected(name: ComponentName) {
            service = null
            cancel()
        }
    }
    private val permission = "android.permission.ACCESS_LOCAL_NETWORK"
    private val request = registerForActivityResult(RequestPermission()) {
        if (it) startHost() else status = t("Nearby access denied", "تم رفض إذن الشبكة المحلية")
    }
    private val picker = registerForActivityResult(OpenDocument()) { uri ->
        if (uri != null) thread {
            val result = try {
                val ok = contentResolver.openInputStream(uri)?.use { Probe.checkLocal(it) } == true
                if (ok) t("Test file verified", "تم التحقق من ملف الاختبار")
                else t("Different file", "ملف مختلف")
            } catch (_: Exception) { t("Cannot read document", "تعذّرت قراءة الملف") }
            runOnUiThread { if (!active) status = result }
        }
    }
    private fun refresh() {
        addresses = runCatching {
            NetworkInterface.getNetworkInterfaces().toList().flatMap { it.inetAddresses.toList() }
                .filterIsInstance<Inet4Address>().filter { it.isSiteLocalAddress }
        }.getOrDefault(emptyList())
        selected = 0
    }
    private fun startHost() {
        if (active || !acknowledged) return
        if (Build.VERSION.SDK_INT >= 37 && checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
            request.launch(permission)
            return
        }
        if (addresses.isEmpty()) refresh()
        val ip = addresses.getOrNull(selected) ?: run {
            status = t("Join a private Wi-Fi network", "اتصل بشبكة واي فاي خاصة")
            return
        }
        val host = service ?: return
        active = true
        count = 0
        status = t("Opening session", "جارٍ بدء الجلسة")
        host.host(ip) { state, bytes, file ->
            count = bytes
            active = state == State.WAITING || state == State.TRANSFER
            status = when (state) {
                State.WAITING -> t("Waiting for DSi · 2 min", "بانتظار الجهاز · دقيقتان")
                State.TRANSFER -> if (bytes <= 24576) t("Uploading test", "جارٍ رفع الاختبار") else t("Verifying readback", "جارٍ التحقق من الاسترجاع")
                State.VERIFIED -> t("Verified", "تم التحقق") + " · " + file
                State.TIMEOUT -> t("Session timed out. Check the DSi probe folder.", "انتهت مهلة الجلسة. افحص مجلد الاختبار في الجهاز.")
                State.ERROR -> t("Session failed. Check the DSi.", "فشلت الجلسة. تحقّق من الجهاز.")
            }
        }
    }
    private fun cancel() {
        service?.stop()
        active = false
        status = t("Stopped. Check the DSi probe folder.", "تم الإيقاف. افحص مجلد الاختبار في الجهاز.")
    }
    override fun onStart() {
        super.onStart()
        bound = bindService(Intent(this,HostService::class.java),connection,BIND_AUTO_CREATE)
    }
    override fun onStop() {
        if (active) cancel()
        if (bound) unbindService(connection)
        bound = false
        service = null
        super.onStop()
    }
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        refresh()
        setContent {
            val colors = if (isSystemInDarkTheme()) darkColorScheme(
                primary=Color(0xff71e5d0), background=Color(0xff12162d),
                surfaceContainer=Color(0xff222946)
            ) else lightColorScheme(primary=Color(0xff00695c), background=Color(0xfff5f6ff),
                surfaceContainer=Color(0xffe6ebfb))
            MaterialTheme(colorScheme=colors) {
                Surface(color=colors.background, modifier=Modifier.fillMaxSize()) {
                    Column(Modifier.safeDrawingPadding().verticalScroll(rememberScrollState())
                        .padding(24.dp), verticalArrangement=Arrangement.spacedBy(16.dp)) {
                        Text("DSi Link", style=MaterialTheme.typography.displaySmall)
                        Text(t("EXPERIMENTAL DIAGNOSTIC", "اختبار تشخيصي تجريبي"), color=colors.primary)
                        Text(t("Isolated LAN only. No encryption or pairing. Sends a generated test file only.",
                            "شبكة محلية معزولة فقط. بلا تشفير أو اقتران. يُرسل ملف اختبار مولّد فقط."))
                        Text(t("Personal files and LocalSend are locked pending device security validation.",
                            "نقل الملفات الشخصية وLocalSend معطّلان حتى التحقق من أمان الجهاز."))
                        Row {
                            Checkbox(checked=acknowledged, onCheckedChange={acknowledged=it}, enabled=!active)
                            Text(t("I am on an isolated trusted LAN, with no internet uplink.",
                                "أنا متصل بشبكة محلية معزولة وموثوقة بلا اتصال بالإنترنت."),
                                modifier=Modifier.weight(1f).padding(top=12.dp))
                        }
                        Surface(shape=RoundedCornerShape(24.dp), color=colors.surfaceContainer) {
                            Column(Modifier.fillMaxWidth().padding(20.dp),
                                verticalArrangement=Arrangement.spacedBy(14.dp)) {
                                Text(t("Host address", "عنوان المضيف"))
                                Text(addresses.getOrNull(selected)?.hostAddress?.let { "\u200E$it:4747" } ?: "—",
                                    fontFamily=FontFamily.Monospace, style=MaterialTheme.typography.titleLarge)
                                TextButton(enabled=!active, onClick={
                                    if (addresses.size>1) selected=(selected+1)%addresses.size else refresh()
                                }) { Text(if(addresses.size>1) t("Next interface","العنوان التالي") else t("Refresh","تحديث")) }
                                HorizontalDivider()
                                Text(status.ifBlank { t("Ready","جاهز") })
                                LinearProgressIndicator(progress={count/49152f},modifier=Modifier.fillMaxWidth())
                                Text(t("Upload", "رفع") + " ${minOf(count,24576)/1024} / 24 KiB  ·  " +
                                    t("Readback", "استرجاع") + " ${maxOf(0,count-24576)/1024} / 24 KiB",
                                    fontFamily=FontFamily.Monospace)
                            }
                        }
                        Button(enabled=service!=null && (active || acknowledged),onClick={if(active) cancel() else startHost()}, modifier=Modifier.fillMaxWidth().heightIn(min=54.dp)) {
                            Text(if(active) t("Stop session","إيقاف الجلسة") else t("Start test session","بدء جلسة اختبار"))
                        }
                        OutlinedButton(onClick={picker.launch(arrayOf("*/*"))}, enabled=!active, modifier=Modifier.fillMaxWidth()) {
                            Text(t("Verify local test file","تحقّق من ملف اختبار محلي"))
                        }
                        Text(t("Keep this screen open. A picked file stays on this device.",
                            "أبقِ هذه الشاشة مفتوحة. يبقى الملف المختار على هذا الجهاز."), style=MaterialTheme.typography.bodyMedium)
                    }
                }
            }
        }
    }
}
