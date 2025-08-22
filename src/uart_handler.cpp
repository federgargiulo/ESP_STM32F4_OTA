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
				this->reading = 1;
				this->rxBuffer[0] = '\0';
				this->rxBufferPtr = 0;
				}
			}
		else
			{
			if (inByte == this->end_of_packet_char) // received end of message character
				{
				this->reading = 0;
				this->processLine();
				}
			else
				{
				this->rxBuffer[this->rxBufferPtr] = inByte; // appends message character at end of buffer
				if (this->rxBufferPtr < (SERIAL_RX_BUFFER_SIZE - 1))
					this->rxBufferPtr++;
				}
			}
		}
	}


// -----------------------------------------------------------------------------



void UartHandler::processLine()
	{
	/*Serial.print("[UartHandler] received line: ");
	Serial.println(this->rxBuffer);*/
	// splits message in tokens
	int tokenCount = this->charStringSplit(this->rxBuffer, this->separator_chars, this->bufferTokens);
	// then calls message handler callback
	this->onMessageCallback(this->bufferTokens, tokenCount);
	}



// -----------------------------------------------------------------------------


void UartHandler::sendMessage(const char* message)
	{
	// Serial.print("[UartHandler::sendMessage]: '");
	// Serial.print(message);
	// Serial.println("'");
	//
	this->serial->write(this->start_of_packet_char);
	this->serial->print(message);
	this->serial->write(this->end_of_packet_char);
	}


// -----------------------------------------------------------------------------


uint8_t UartHandler::charStringSplit(char* input, char* separators, char** tokens)
	{
	//char str[] ="CMD|TEST|ARGUMENT|1";
	Serial.print("INPUT string: ");
	Serial.println(input);
	//
	unsigned char tokens_count = 0;
	char* token;
	char* rest = input;
	while ((token = strtok_r(rest, separators, &rest)))
		{
		//printf("%s\n", token);
		*tokens++ = token;
		//Serial.println(token);
		tokens_count++;
		}
	return tokens_count;
	}


// -----------------------------------------------------------------------------
