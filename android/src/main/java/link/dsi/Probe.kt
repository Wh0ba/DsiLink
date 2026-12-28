package link.dsi

import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.InputStream
import java.net.Socket
import java.security.MessageDigest
import java.security.SecureRandom

object Probe {
    private const val magic = 0x444c3031
    private const val block = 8192
    private const val total = block * 3

    fun checkLocal(stream: InputStream): Boolean = stream.buffered().use {
        for (i in 0 until total) if (it.read() != i % 251) return false
        it.read() == -1
    }

    fun send(socket: Socket, progress: (Int) -> Unit): String {
        val output = DataOutputStream(socket.getOutputStream().buffered())
        val input = DataInputStream(socket.getInputStream().buffered())
        val id = SecureRandom().nextInt().let { if (it == 0) 1 else it }
        val sha = MessageDigest.getInstance("SHA-256")
        var offset = 0
        for (seq in 1..8) {
            val op = when (seq) { 1 -> 1; 5 -> 3; in 2..4 -> 2; else -> 4 }
            val bytes = when (op) {
                1, 4 -> ByteArray(0)
                2 -> ByteArray(block) { ((it + offset) % 251).toByte() }.also { sha.update(it) }
                else -> sha.digest()
            }
            if (seq == 6) offset = 0
            output.writeInt(magic)
            output.writeByte(op)
            output.writeByte(0)
            output.writeShort(seq)
            output.writeInt(id)
            output.writeInt(offset)
            output.writeInt(bytes.size)
            output.write(bytes)
            output.flush()
            if (op == 2 || op == 4) offset += block
            check(input.readInt() == magic)
            val status = input.readUnsignedByte()
            check(input.readUnsignedByte() == 0 && input.readUnsignedShort() == seq)
            check(input.readInt() == id && status == 128) { "Status $status" }
            check(input.readInt() == offset)
            check(input.readInt() == when(op) { 3 -> 32; 4 -> block; else -> 0 })
            if (op == 3) {
                val result = ByteArray(32)
                input.readFully(result)
                check(result.contentEquals(bytes))
            } else if (op == 4) {
                val result = ByteArray(block)
                input.readFully(result)
                check(result.indices.all { result[it] == ((offset-block+it)%251).toByte() })
                progress(total + offset)
            } else progress(offset)
        }
        return "%08x.bin".format(java.util.Locale.ROOT, id)
    }
}
