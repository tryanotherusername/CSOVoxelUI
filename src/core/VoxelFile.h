#pragma once

#include "Types.h"
#include <cstring>
#include <vector>

class IVoxelFile
{
public:
	virtual void Write(const void* data, uint32_t size) = 0;
	virtual bool Read(void* data, uint32_t size) = 0;
	virtual ~IVoxelFile() = default;
};

class CVoxelMemFile : public IVoxelFile
{
public:
	const uint8_t* m_pOriginalData = nullptr;
	const uint8_t* m_pEnd = nullptr;
	const uint8_t* m_pDataReadWrite = nullptr;

	CVoxelMemFile() = default;
	CVoxelMemFile(const uint8_t* data, size_t size)
		: m_pOriginalData(data), m_pEnd(data + size), m_pDataReadWrite(data) {}

	size_t Remaining() const
	{
		return (m_pDataReadWrite && m_pEnd && m_pDataReadWrite <= m_pEnd)
			? (size_t)(m_pEnd - m_pDataReadWrite)
			: 0;
	}

	bool CanRead(uint32_t size) const
	{
		return m_pDataReadWrite && m_pEnd && Remaining() >= size;
	}

	void Write(const void*, uint32_t) override {}

	bool Read(void* data, uint32_t size) override
	{
		if (!CanRead(size))
			return false;
		if (size > 0)
		{
			std::memcpy(data, m_pDataReadWrite, size);
			m_pDataReadWrite += size;
		}
		return true;
	}
};

class CVoxelWriteBuffer : public IVoxelFile
{
public:
	std::vector<uint8_t> m_buffer;

	void Write(const void* data, uint32_t size) override
	{
		if (size == 0 || !data)
			return;
		const uint8_t* bytes = static_cast<const uint8_t*>(data);
		m_buffer.insert(m_buffer.end(), bytes, bytes + size);
	}

	bool Read(void*, uint32_t) override { return false; }
};
