#include "uart_handler.h"

// -----------------------------------------------------------------------------


void UartHandler::begin(HardwareSerial* serial)
	{
	this->serial = serial;
	this->reading = 0;
	this->initialized = 1;
	}


// -----------------------------------------------------------------------------


void UartHandler::doReceive()
{
	if (!this->initialized)
		return;
	//
	// exits if mutex is locked
	//if(*(this->mutex_ptr) == 1)
	//	return;
	//
	while (this->serial->available())
		{
		//
		char inByte = this->serial->read();
		// DEBUG
		//this->serial->write(inByte);
		//
		if (this->reading == 0) // still waiting for start of message
			{
			if (inByte == this->start_of_packet_char) // received start of message
				{
				this->reading = 1;	// marks state as "reading"
				this->packetLength = 0; // resets packet length counter
				this->rxBuffer[0] = '\0';
				this->rxBufferPtr = 0;
				}
			}
		else
			{
			if (this->packetLength > 0 && inByte == this->end_of_packet_char) // received end of message character
				{
				this->reading = 0;
				this->_processIncomingPacket();
				}
			else
				{
				this->rxBuffer[this->rxBufferPtr] = inByte; // appends message character at end of buffer
				if (this->rxBufferPtr < (UART_RX_BUFFER_SIZE - 1))
					this->rxBufferPtr++;
				this->packetLength++; // increases packet length counter
				if (this->packetLength > sizeof(this->txBuffer))
				{
					this->reading = 0; // stop if overflow
				}
			}
		}
	}
}


// -----------------------------------------------------------------------------


void UartHandler::_processIncomingPacket()
{
	if (this->_validatePacketChecksum())
	{
		Serial.println("Valid Checksum Received");
		// packet checksum is valid, overwriting checksum byte with end-of-string ('\0')
		this->rxBuffer[--this->packetLength] = '\0';
		// splits message in tokens
		int tokenCount = this->_charStringSplit(this->rxBuffer + 1, this->separator_chars, this->bufferTokens);
		// then calls external message handler callback
		this->onMessageCallback(this->bufferTokens, tokenCount);
	}
	else
		Serial.println("Invalid Checksum Received");
}



// -----------------------------------------------------------------------------


void UartHandler::sendMessage(const char* payload)
	{
	// encapsulates a message to send
	// format:
	//		[0] : this->start_of_packet_char
	//		[1] : length, in bytes, of message payload (including termination char)
	//		[..]: message payload (including termination char)
	//		[]  : checksum of lenght + payload and termination char
	//		[]  : this->end_of_packet_char
	//
	// writes start_of_packet_char on uart
	//this->serial->write(this->start_of_packet_char);
	//
	// writes message payload and termination char in tx buffer, getting the total length
	uint8_t payloadLength = snprintf(this->txBuffer, sizeof(this->txBuffer) - 2, "%s%c", payload, this->packet_termination_char);
	//Serial.printf("UART SENDING (<len><payload><crc>): %s\r\n", this->txBuffer);
	//Serial.printf("UART SENDING dim: %d\r\n", payloadLength);
	// writes total payload length in byte 0
	//this->txBuffer[1] = payloadLength;
	// compute and store checksum (of length + payload)
	this->txBuffer[payloadLength ] = this->_computeChecksum(this->txBuffer+1, payloadLength-1);
	//Serial.printf("UART CHECKSUM: %d\r\n", this->txBuffer[payloadLength]);
	// send message: [length][payload+termination][checksum]
	this->serial->write(this->txBuffer, payloadLength + 1);
	// writes end_of_packet_char on uart
	this->serial->write(this->end_of_packet_char);
	
	}


// -----------------------------------------------------------------------------


uint8_t UartHandler::_charStringSplit(char* input, char* separators, char** tokens)
{
	Serial.printf("INPUT string: %s\r\n", input);
	unsigned char tokens_count = 0;
	char* token;
	char* rest = input;
	while ((token = strtok_r(rest, separators, &rest)))
		{
		//printf("%s\r\n", token);
		*tokens++ = token;
		//Serial.println(token);
		tokens_count++;
		}
	return tokens_count;
}


// -----------------------------------------------------------------------------


uint8_t UartHandler::_computeChecksum(const char* source, uint16_t length)
{
	uint8_t csum = 0;
	//
	for (uint16_t i = 0; i < length; i++)
		csum = (csum + source[i]) % 256;// prima era 0xFF;
	//
	// ???
	if ((csum == 0) || (csum == 2) || (csum == 3))
		csum += 10;
	//
	return csum;
}


// -----------------------------------------------------------------------------


bool UartHandler::_validatePacketChecksum()
{
    // valid packet length must be at least 3 bytes (len + data + 1 byte of checksum)
    if (this->packetLength < 3)
        return false;

    // checksum ricevuto dal pacchetto (ultimo byte)
    uint8_t receivedChecksum = this->rxBuffer[this->packetLength - 1];

    // checksum calcolato sul payload (tutti i byte tranne l'ultimo)
    uint8_t calculatedChecksum = this->_computeChecksum(this->rxBuffer, this->packetLength - 1);

    // stampa debug
    Serial.printf("Checksum received: 0x%02X, calculated: 0x%02X\r\n",
                  receivedChecksum, calculatedChecksum);

    // confronto
    return (receivedChecksum == calculatedChecksum);
}

// -----------------------------------------------------------------------------

