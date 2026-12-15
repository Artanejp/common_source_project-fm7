#pragma once

#include <QIODevice>
#include "../fifo.h"


/* ToDo: 2026-12-16 K.O
   共有FIFOとファイルI/Oは分離した方がいい感じがするなぁ(´・ω・｀)
   なので、後で組み替える(´・ω・｀)
   上がったらこのコメントも消す予定(´・ω・｀)
*/
QT_BEGIN_NAMESPACE

class OSD_FIFO : public QIODevice {
private:
	std::shared_ptr<uint8_t> m_buf;
	std::atomic<ssize_t>     m_bufsize;
	std::atomic<ssize_t>     m_remain;
	std::atomic<size_t>      m_rptr;
	std::atomic<size_t>      m_wptr;
	std::atomic<size_t>      m_is_read;
	std::atomic<size_t>      m_is_write;
	std::recursive_timed_mutex _locker m_mutex;
public:
	OSD_FIFO(size_t bytes, QObject *parent = nullptr) : QIODevice(parent)
	{
		m_wptr = 0;
		m_rptr = 0;
		m_remain = 0;
		m_bufsize = (ssize_t)bytes;
		m_is_read = false;
		m_is_write = false;
		m_buf.reset();
		if(bytes > 0) {
			m_buf.reset(new uint8_t[bytes]);
			if(m_buf.get() != nullptr) {
				m_remain = bytes;
			}
		}
	}
	~OSD_FIFO()
	{
	}
	bool atEnd() override
	{
		if((m_buf.get() == nullptr) || (!(m_is_read.load()) && !(m_is_write.load()))){
			return true;
		}
		return (m_remain.load() <= 0) ? true : false;
	}
	qint64 bytesAvailable() const override
	{
		if((m_buf.get() == nullptr) || (m_bufsize.load() <= 0) || (!(m_is_read.load()) && !(m_is_write.load()))) {
			return 0;
		}
		return ((qint64)(m_bufsize.load()) + QIODevice::bytesAvailable());
	}
	qint64 bytesToWrite() const override
	{
		if((m_buf.get() == nullptr) || (m_bufsize.load() <= 0) || !(m_is_write.load())) {
			return 0;
		}
		std::lock_guard<std::recursive_timed_mutex> _locker(m_mutex);
		if(m_remain.load() < 0) {
			m_remain = 0;
		}
		return (qint64)(m_remain.load());
	}
	void close() override
	{
		std::lock_guard<std::recursive_timed_mutex> _locker(m_mutex);
		if((m_is_open.load()) && (m_buf.get() != nullptr) && (m_bufsize.load() > 0)) {
			memset(m_buf.get(), 0x00, m_bufsize.load());
		}
		m_is_open = false;
		m_wptr = 0;
		m_rptr = 0;
		m_remain = 0;
		QIODevice::close();
		emit aboutToClose();
	}
	bool isSequential() const override
	{
		return true;
	}
	bool open(QIODeviceBase::OpenMode mode) override
	{
		if((m_bufsize.load() <= 0) || (m_buf.get() == nullptr)) {
			return false;
		}
		std::lock_guard<std::recursive_timed_mutex> _locker(m_mutex);
		bool prev_read = m_is_read.load();
		bool prev_write = m_is_write.load();
		if((mode & QIODeviceBase::ReadWrite) == QIODeviceBase::NotOpen) {
			return false;
		}
		if((mode & QIODeviceBase::ReadOnly)  != QIODeviceBase::NotOpen) {
			m_is_read = true;
		}
		if((mode & QIODeviceBase::WriteOnly)  != QIODeviceBase::NotOpen) {
			m_is_write = true;
		}
		bool _is_open = QIODevice::open(mode);
		if((_is_open) && ((m_is_read.load()) || (m_is_write.load())) && (m_buf.get() != nullptr)) {
			if(!(prev_read) && !(prev_write)) {
				m_remain = m_bufsize.load();
			} else if(m_remain.load() < 0) {
				m_remain = 0;
			} else if(m_remain.load() > m_bufsize.load()) {
				m_remain = m_bufsize.load();
			}
			return true;
		}
		if(_is_open) {
			QIODevice::close();
		}
		return false;
	}
	qint64 pos() const override
	{
		return 0;
	}
	bool reset() override
	{
		if((m_buf.load() == nullptr) /*|| (!(m_is_read.load()) && !(m_is_write.load())) */|| (m_bufsize.load() <= 0)){
			return false; // Error.
		}
		std::lock_guard<std::recursive_timed_mutex> _locker(m_mutex);
		std::shared_ptr<uint8_t> _p = m_buf;
		uint8_t* p = _p.get();
		memset(p, 0x00, m_bufsize.load());
		m_rptr = 0;
		m_wptr = 0;
		m_remain = m_bufsize.load();
		return QIODevice::reset();
		//return true;
	}
	bool seek(qint64 pos) override
	{
		return false;
	}
	qint64 size() const override
	{
		return bytesAvailable();
	}
	
protected:
	qint64 readData(char *data, qint64 maxsize) override
	{
		if((m_buf.get() == nullptr) || (data == nullptr) || (maxsize <= 0) || !(m_is_read.load())){
			return -1; // Error.
		}
		std::lock_guard<std::recursive_timed_mutex> _locker(m_mutex);
		if(m_remain.load() > 0) {
			std::shared_ptr<uint8_t> _ptr = m_buf;
			uint8_t* _buf = _ptr.get();
			
			size_t r_size = (size_t)(m_remain.load());
			if((size_t)maxsize < r_size) {
				r_size = (size_t)maxsize;
			}
			ssize_t r_size2 = (ssize_t)r_size;
			bool is_wrap = false;
			size_t rdst = m_rptr.load() + r_size;
			if(rdst > m_bufsize.load()) {
				is_wrap = true;
			}
			if(is_wrap) {
				size_t __size1 = m_bufsize.load() - m_rptr.load();
				size_t __count = 0;
				memcpy(&(data[0]), &(_buf[m_rptr.load()]), __size1);
				m_rptr += __size1;
				if(m_rptr.load() >= m_bufsize.load()) {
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
						if(m_rptr.load() >= m_bufsize.load()) {
							m_rptr = 0;
						}
					}
				}
				return (qint64)__count;
			} else {
				memcpy(&(data[0]), &(_buf[m_rptr.load()]), r_size);
				m_rptr += r_size;
				m_remain -= r_size;
				if(m_remain.load() < 0) {
					m_remain = 0;
				}
				if(m_rptr.load() >= m_bufsize.load()) {
					m_rptr = 0;
				}
				return (qint64)r_size;
			}
		}
		return 0; // No Data.
	}
	qint64 writeData(char *data, qint64 maxsize) override
	{
		if((m_buf.get() == nullptr) || (data == nullptr) || (maxsize <= 0) || !(m_is_write.load())){
			return -1; // Error.
		}
		std::lock_guard<std::recursive_timed_mutex> _locker(m_mutex);
		if(m_remain.load() < m_bufsize.load()) {
			std::shared_ptr<uint8_t> _ptr = m_buf;
			uint8_t* _buf = _ptr.get();
			size_t w_size = (size_t)(m_bufsize.load() - m_remain.load());
			if((size_t)maxsize < w_size) {
				w_size = (size_t)maxsize;
			}
			ssize_t w_size2 = (ssize_t)w_size;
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
				m_remain += __size1;
				w_size2 -= __size1;
				__count += __size1;
				if(m_remain.load() > m_bufsize.load()) {
					m_remain = m_bufsize.load();
				}
				if((m_remain.load() < m_bufsize.load()) && (w_size2 > 0) && (m_wptr.load() == 0)) {
					if((m_bufsize.load() - m_remain.load()) < w_size2) {
						w_size2 = m_bufsize.load() - m_remain.load();
					}
					if(w_size2 > 0) {
						memcpy(&(_buf[__size1]), &(data[0]), w_size2);
						__count += w_size2;
						m_wptr += w_size2;
						if(m_wptr.load() >= m_bufsize.load()) {
							m_wptr = 0;
						}
						m_remain += w_size2;
						if(m_remain.load() > m_bufsize.load()) {
							m_remain = m_bufsize.load();
						}
					}
				}
				return (qint64)__count;
			} else {
				memcpy(&(_buf[m_wptr.load()]), &(data[0]),  w_size);
				m_wptr += w_size;
				m_remain += w_size;
				if(m_remain.load() > m_bufsize.load()) {
					m_remain = m_bufsize.load();
				}
				if(m_wptr.load() >= m_bufsize.load()) {
					m_wptr = 0;
				}
				return (qint64)w_size;
			}
		}
		return 0; // No Data.
	}
};


QT_END_NAMESPACE

