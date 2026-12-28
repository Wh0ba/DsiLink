import link.dsi.Probe
import java.net.ServerSocket
import java.net.InetAddress
import java.io.ByteArrayInputStream

fun main() {
    val data = ByteArray(24576) { (it%251).toByte() }
    check(Probe.checkLocal(ByteArrayInputStream(data)))
    check(!Probe.checkLocal(ByteArrayInputStream(data.copyOf(24575))))
    check(!Probe.checkLocal(ByteArrayInputStream(data+0.toByte())))
    ServerSocket(0, 1, InetAddress.getByName("127.0.0.1")).use { host ->
        host.soTimeout = 10000
        println(host.localPort)
        val progress = mutableListOf<Int>()
        val file = host.accept().use { socket -> Probe.send(socket) { progress.add(it); println(it) } }
        check(progress == listOf(0,8192,16384,24576,32768,40960,49152))
        println(file)
        check(java.io.File(file).readBytes().contentEquals(data))
    }
}
