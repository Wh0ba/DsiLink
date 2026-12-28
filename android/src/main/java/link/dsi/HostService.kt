package link.dsi

import android.app.Service
import android.content.Intent
import android.os.Binder
import android.os.Handler
import android.os.Looper
import java.net.*
import kotlin.concurrent.thread

/** A single foreground-screen session. No wake lock or background listener. */
class HostService : Service() {
    inner class Local : Binder() { val instance get() = this@HostService }
    override fun onBind(intent: Intent) = Local()
    private val ui = Handler(Looper.getMainLooper())
    private var session: Session? = null

    private class Session {
        @Volatile var stopped = false
        @Volatile var listener: ServerSocket? = null
        @Volatile var client: Socket? = null
        fun close() {
            stopped = true
            runCatching { listener?.close() }
            runCatching { client?.close() }
        }
    }

    enum class State { WAITING, TRANSFER, VERIFIED, TIMEOUT, ERROR }
    fun host(ip: Inet4Address, report: (State,Int,String) -> Unit) {
        require(ip.isSiteLocalAddress)
        stop()
        val item = Session()
        session = item
        fun post(state: State, count: Int = 0, file: String = "") {
            ui.post {
                if (session === item) {
                    if (state != State.WAITING && state != State.TRANSFER) session = null
                    report(state, count, file)
                }
            }
        }
        // A stalled peer cannot extend the session indefinitely by sending
        // one byte at a time inside the socket's idle timeout.
        val expire = Runnable {
            if (session === item) {
                session = null
                item.close()
                report(State.TIMEOUT, 0, "")
            }
        }
        thread(name="DSiLink-session") {
            try {
                ServerSocket().use { server ->
                    item.listener = server
                    if (item.stopped) return@thread
                    server.bind(InetSocketAddress(ip,4747),1)
                    server.soTimeout = 120000
                    post(State.WAITING)
                    server.accept().use { client ->
                        item.client = client
                        if (item.stopped) return@thread
                        server.close()
                        client.soTimeout = 20000
                        ui.postDelayed(expire, 120000)
                        val file = Probe.send(client) { post(State.TRANSFER,it) }
                        post(State.VERIFIED,49152,file)
                    }
                }
            } catch (_: SocketTimeoutException) { post(State.TIMEOUT) }
              catch (_: Exception) { post(State.ERROR) }
            finally {
                ui.removeCallbacks(expire)
                item.close()
            }
        }
    }
    fun stop() {
        session?.close()
        session = null
    }
    override fun onDestroy() {
        stop()
        super.onDestroy()
    }
}
