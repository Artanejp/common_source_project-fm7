#include "../../common.h"
#include "./sound_fifo.h"
#include <limits.h>

SOUND_FIFO::SOUND_FIFO(size_t bytes, QObject *parent)
	: QIODevice(parent)
{
	m_wptr = 0;
	m_rptr = 0;
	m_remain = 0;
	m_is_read = false;
	m_is_write = false;
	m_buf.reset();
	bytes = check_size_limit(bytes);
	if(bytes > 0) {
		m_bufsize = (ssize_t)bytes;
		m_buf.reset(new uint8_t[bytes]);
		if(m_buf.get() != nullptr) {
			m_remain = bytes;
		}
	}
}

SOUND_FIFO::~SOUND_FIFO()
{
	// De-Allocating will be supported by std::shared_ptr.
	if((b_is_opened()) || (isOpen())) {
		close();
	}
}

/*
 * Unique internal functions.
 */
inline int SOUND_FIFO::check_size_limit(int& r)
{
	__LIKELY_IF(r > INT_MAX) {
		r = INT_MAX;
	}
	__UNLIKELY_IF(r >= (int)(SIZE_MAX / 2)) {
		r = (int)((SIZE_MAX / 2) - 1);
	}
	return r;
}

inline size_t SOUND_FIFO::check_size_limit(size_t& r)
{
	__LIKELY_IF(r > (size_t)INT_MAX) {
		r = (size_t)INT_MAX;
	}
	__UNLIKELY_IF(r >= (SIZE_MAX / 2)) {
		r = (SIZE_MAX / 2) - 1;
	}
	return r;
}

inline int SOUND_FIFO::check_size_limit(std::atomic<int>& r)
{
	int __rr = r.load();
	__UNLIKELY_IF(__rr > (int)INT_MAX) {
		r = (int)INT_MAX;
		__rr = (int)INT_MAX;
	}
	__UNLIKELY_IF(__rr >= (int)(SIZE_MAX / 2)) {
		r = (int)((SIZE_MAX / 2) - 1);
		__rr = (int)((SIZE_MAX / 2) - 1);
	}
	return __rr;
}

qint64 SOUND_FIFO::readDataInternal(char *data, qint64 maxsize)
{
	if((m_buf.get() == nullptr) || (data == nullptr) || (maxsize <= 0) || !(m_is_read) || (m_bufsize.load() <= 0)){
		return -1; // Error.
	}
	if(m_remain.load() <= 0) {
		m_remain = 0;
		return 0; // NOOP
	}
	if(m_rptr.load() >= (size_t)(m_bufsize.load())) {  // ToDo: Don't assume as error? 20261217 K.O
		m_rptr = m_rptr.load() % (size_t)(m_bufsize.load());
	}
	int __remain = m_remain.load();
	int __maxsize = (int)maxsize;
	check_size_limit(__remain);
	check_size_limit(__maxsize);
	if(__remain <= 0) {
		m_remain = 0;
		return 0; // NOP
	}
	
	{
		std::lock_guard<std::recursive_mutex> _locker(m_mutex);
		std::shared_ptr<uint8_t> _ptr = m_buf;
		uint8_t* _buf = _ptr.get();

		size_t r_size = (size_t)__remain;
		if((size_t)__maxsize < r_size) {
			r_size = (size_t)__maxsize;
		}
		int r_size2 = (int)r_size;
		bool is_wrap = false;
		size_t rdst = m_rptr.load() + r_size;
		size_t __bufsize = (size_t)(m_bufsize.load());
		if(rdst > __bufsize) {
			is_wrap = true;
		}
		if(is_wrap) {
			size_t __size1 = __bufsize - m_rptr.load();
			size_t __count = 0;
			memcpy(&(data[0]), &(_buf[m_rptr.load()]), __size1);
			m_rptr += __size1;
			if(m_rptr.load() >= __bufsize) {
				m_rptr = 0;
			}
			m_remain -= __size1;
			r_size2 -= __size1;
			__count += __size1;
			if((m_remain.load() > 0) && (r_size2 > 0) && (m_rptr.load() == 0)) {
				if(m_remain.load() < r_size2) {
					r_size2 = m_remain.load();
				}
				if(r_size2 > 0) {
					memcpy(&(data[__size1]), &(_buf[0]), r_size2);
					__count += r_size2;
					m_rptr += r_size2;
				}
			}
			if(m_rptr.load() >= (size_t)(m_bufsize.load())) {
				m_rptr = m_rptr.load() % (size_t)(m_bufsize.load());
			}
			return (qint64)__count;
		} else {
			memcpy(&(data[0]), &(_buf[m_rptr.load()]), r_size);
			m_rptr += r_size;
			m_remain -= r_size;
			if(m_remain.load() < 0) {
				m_remain = 0;
			}
			if(m_rptr.load() >= (size_t)(m_bufsize.load())) {
				m_rptr = m_rptr.load() % (size_t)(m_bufsize.load());
			}
			return (qint64)r_size;
		}
	}
	return 0; // No Data.
}

qint64 SOUND_FIFO::writeDataInternal(const char *data, qint64 maxsize)
{
	if((m_buf.get() == nullptr) || (data == nullptr) || (maxsize <= 0) || !(m_is_write) || (m_bufsize.load() <= 0)){
		return -1; // Error.
	}
	if(m_remain.load() > (size_t)(m_bufsize.load())) { // Overflow
		m_remain = (size_t)(m_bufsize.load());
	}
	if(m_wptr.load() >= (size_t)(m_bufsize.load())) {  // ToDo: Don't assume as error? 20261217 K.O
		m_wptr = m_wptr.load() % (size_t)(m_bufsize.load());
	}
	int __remain = m_remain.load();
	int __maxsize = (int)maxsize;
	check_size_limit(__remain);
	check_size_limit(__maxsize);
	if(__remain < 0) {
		__remain = 0;
	}
	if(__remain >= m_bufsize.load()) {
		return 0; // NOP
	}
	{
		std::lock_guard<std::recursive_mutex> _locker(m_mutex);
		std::shared_ptr<uint8_t> _ptr = m_buf;
		uint8_t* _buf = _ptr.get();
		size_t w_size = (size_t)(m_bufsize.load() - __remain);
		if((size_t)maxsize < w_size) {
			w_size = (size_t)maxsize;
		}
		int w_size2 = (int)w_size;
		bool is_wrap = false;
		size_t wdst = m_wptr.load() + w_size;
		if(wdst > m_bufsize.load()) {
			is_wrap = true;
		}
		if(is_wrap) {
			size_t __size1 = m_bufsize.load() - m_wptr.load();
			size_t __count = 0;
			memcpy(&(_buf[m_wptr.load()]), &(data[0]), __size1);
			m_wptr += __size1;
			if(m_wptr.load() >= m_bufsize.load()) {
				m_wptr = 0;
			}
			__remain += __size1;
			w_size2 -= __size1;
			__count += __size1;
			if(__remain > m_bufsize.load()) {
				__remain = m_bufsize.load();
			}
			m_remain = __remain;
			if((__remain < m_bufsize.load()) && (w_size2 > 0) && (m_wptr.load() == 0)) {
				if((m_bufsize.load() - __remain) < w_size2) {
					w_size2 = m_bufsize.load() - __remain;
				}
				if(w_size2 > 0) {
					memcpy(&(_buf[0]), &(data[__size1]), w_size2);
					__count += w_size2;
					m_wptr += w_size2;
					__remain += w_size2;
					if(m_wptr.load() >= (size_t)(m_bufsize.load())) {
						m_wptr = m_wptr.load() % (size_t)(m_bufsize.load());
					}
					if(__remain > m_bufsize.load()) {
						__remain = m_bufsize.load();
					}
					m_remain = __remain;
				}
			}
			if(__count > (size_t)(m_bufsize.load())) {
				__count = (size_t)(m_bufsize.load());
			}
			return (qint64)__count;
		} else {
			memcpy(&(_buf[m_wptr.load()]), &(data[0]),  w_size);
			m_wptr += w_size;
			__remain += w_size;
			if(__remain > m_bufsize.load()) {
				__remain = m_bufsize.load();
			}
			if(m_wptr.load() >= (size_t)(m_bufsize.load())) {
				m_wptr = m_wptr.load() % (size_t)(m_bufsize.load());
			}
			m_remain = __remain;
			return (qint64)w_size;
		}
	}
	return 0; // No Data.
}

/*
 * Unique public functions.
 */
int SOUND_FIFO::setLocalBuffer(uint8_t *buf, size_t bufsize, bool force_replace)
{
	check_size_limit(bufsize);
	if((bufsize == 0) || (buf == nullptr)) {
		return -1; // Unable to replace.
	}
	bool be_replace = false;
	std::lock_guard<std::recursive_mutex> _locker(m_mutex);
	if((m_buf.get() != nullptr) || (m_bufsize.load() > 0)) {
		be_replace = force_replace;
	} else {
		be_replace = true;
	}
	if(be_replace) {
		m_buf.reset(buf);
		m_bufsize = (int)bufsize;
		reset();
		return bufsize;
	}
	return -1; // Failed.
}

int SOUND_FIFO::reallocBuffer(size_t bufsize)
{
	check_size_limit(bufsize);
	if(bufsize > 0) {
		std::lock_guard<std::recursive_mutex> _locker(m_mutex);
		m_buf.reset(new uint8_t[bufsize]);
		if(m_buf.get() == nullptr) {
			m_bufsize = 0;
			m_rptr = 0;
			m_wptr = 0;
			m_remain = 0;
			m_is_read = false;
			m_is_write = false;
			return -1; // Allocate failed.
		}
		m_bufsize = bufsize;
		reset();
		return bufsize;
	}
	return -1; // Null Buffer.
}

/*
 * Inherited protected functions.
 */

bool SOUND_FIFO::atEnd() const 
{
	if((m_buf.get() == nullptr) || !(b_is_opened()) || !(isOpen())){
		return true;
	}
	return (m_remain.load() <= 0) ? true : false;
}	

qint64 SOUND_FIFO::bytesAvailable() const
{
	int _size = m_bufsize.load();
	if((m_buf.get() == nullptr) || (_size < 0) || !(b_is_opened()) || (isOpen())) {
		return 0;
	}
	return ((qint64)_size + QIODevice::bytesAvailable());
}

qint64 SOUND_FIFO::bytesToWrite() const
{
	if((m_buf.get() == nullptr) || (m_bufsize.load() <= 0) || !(m_is_write)) {
		return 0;
	}
	ssize_t _remain = m_remain.load();
	if(_remain < 0) {
		_remain = 0;
	}
	return (qint64)_remain;
}

void SOUND_FIFO::close()
{
	// Q: Need to care about opening? -- 20261216 K.O
	std::lock_guard<std::recursive_mutex> _locker(m_mutex);
	if((m_buf.get() != nullptr) && (m_bufsize.load() > 0)) {
		memset(m_buf.get(), 0x00, m_bufsize.load());
	}
	m_is_read = false;
	m_is_write = false;
	m_wptr = 0;
	m_rptr = 0;
	m_remain = 0;
	if(isOpen()) {
		QIODevice::close();
	}
	emit aboutToClose();
}

bool SOUND_FIFO::open(QIODeviceBase::OpenMode mode)
{
	if((m_bufsize.load() <= 0) || (m_buf.get() == nullptr)) {
		return false;
	}
	// Allow to reopen - 20261217 K.O
//	if(b_is_opened()) {
//		return true; // OK? already opened.
//	}
	if((mode & QIODeviceBase::ReadWrite) == QIODeviceBase::NotOpen) {
		return false;
	}
	std::lock_guard<std::recursive_mutex> _locker(m_mutex);
	if((mode & QIODeviceBase::ReadOnly)  != QIODeviceBase::NotOpen) {
		m_is_read = true;
	}
	if((mode & QIODeviceBase::WriteOnly)  != QIODeviceBase::NotOpen) {
		m_is_write = true;
	}
	bool _is_open = QIODevice::open(mode);
	
	return ((_is_open) || (m_is_read) || (m_is_write));
}

bool SOUND_FIFO::reset()
{
	if((m_buf.get() == nullptr) /*|| !(b_is_opened()) */|| (m_bufsize.load() <= 0)){
		return false; // Error.
	}
	std::lock_guard<std::recursive_mutex> _locker(m_mutex);
	std::shared_ptr<uint8_t> _p = m_buf;
	uint8_t* p = _p.get();
	memset(p, 0x00, m_bufsize.load());
	m_rptr = 0;
	m_wptr = 0;
	m_remain = m_bufsize.load();
	return QIODevice::reset();
}

/*
 * Inherited protected functions
 */
qint64 SOUND_FIFO::readData(char *data, qint64 maxsize)
{
	qint64 _size = readDataInternal(data, maxsize);
	if(_size > 0) {
		emit bytesWritten(_size);
	}
	return _size;
}

qint64 SOUND_FIFO::writeData(const char *data, qint64 maxsize)
{
	qint64 _size = writeDataInternal(data, maxsize);
	if(_size > 0) {
		emit readyRead();
	}
	return _size;
}

