/*
 * Common Source Code Project for Qt : movie saver.
 * (C) 2026 K.Ohta <whatisthis.sowhat _at_ gmail.com>
 *  License: GPLv2
 *  History: Dec 16, 2026 : Split from qt/osd_sound.cpp and qt/osd_base.h .
 */

#ifndef _QT_SOUND_FIFO_H
#define _QT_SOUND_FIFO_H

#include <QIODevice>
#include <memory>
#include <atomic>
#include <mutex>

QT_BEGIN_NAMESPACE

class SOUND_FIFO : public QIODevice {
	Q_OBJECT
protected:
	std::shared_ptr<uint8_t> m_buf;
	std::atomic<int>     m_bufsize;
	std::atomic<int>     m_remain;
	std::atomic<size_t>      m_rptr;
	std::atomic<size_t>      m_wptr;
	bool      m_is_read;
	bool      m_is_write;
	std::recursive_timed_mutex _locker m_mutex;
	
	/* Unique internal functions */
	inline bool b_is_opened()
	{
		std::lock_guard<std::recursive_timed_mutex> _locker(m_mutex);
		return ((m_is_read) || (m_is_write));
	}
	inline int check_size_limit(int& r);
	inline int check_size_limit(std::atomic<int>& r);
	inline size_t check_size_limit(size_t& r);
	virtual qint64 readDataInternal(char *data, qint64 maxsize);
	virtual qint64 writeDataInternal(char *data, qint64 maxsize);
	
public:
	SOUND_FIFO(size_t bytes = 0, QObject *parent = nullptr);
	~SOUND_FIFO();
	virtual bool atEnd() override;
	virtual qint64 bytesAvailable() const override;
	virtual qint64 bytesToWrite() const override;
	virtual void close() override;
	virtual bool isSequential() const override
	{
		return true;
	}
	virtual bool open(QIODeviceBase::OpenMode mode) override;
	virtual qint64 pos() const override
	{
		return 0;
	}
	virtual bool reset() override;
	bool seek(qint64 pos) override
	{
		return false;
	}
	qint64 size() const override
	{
		return bytesAvailable();
	}

	/* Unique public functions */
public:
	virtual int reallocBuffer(size_t bufsize);
	virtual int setLocalBuffer(uint8_t *buf, size_t bufsize, bool force_replace = false);

	/* Inherited protected functions */
protected:
	virtual qint64 readData(char *data, qint64 maxsize) override;
	virtual qint64 writeData(char *data, qint64 maxsize) override;
};

QT_END_NAMESPACE

#endif /* _QT_SOUND_FIFO_H */
