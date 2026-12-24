package io.nativeforge.core.assets

/** Growable `float` array: millions of values without one boxed object for each. */
internal class FloatList(capacity: Int = 1024) {
    private var data = FloatArray(capacity)
    var size = 0
        private set

    operator fun get(index: Int): Float {
        if (index !in 0 until size) throw IndexOutOfBoundsException("Index $index of $size")
        return data[index]
    }

    operator fun plusAssign(value: Float) {
        if (size == data.size) data = data.copyOf(maxOf(16, size * 2))
        data[size++] = value
    }

    fun toArray(): FloatArray = data.copyOf(size)
}

/** Growable `int` array. */
internal class IntList(capacity: Int = 1024) {
    private var data = IntArray(capacity)
    var size = 0
        private set

    operator fun get(index: Int): Int {
        if (index !in 0 until size) throw IndexOutOfBoundsException("Index $index of $size")
        return data[index]
    }

    operator fun plusAssign(value: Int) {
        if (size == data.size) data = data.copyOf(maxOf(16, size * 2))
        data[size++] = value
    }

    fun copyInto(target: IntArray, at: Int) {
        data.copyInto(target, at, 0, size)
    }

    fun toArray(): IntArray = data.copyOf(size)
}
