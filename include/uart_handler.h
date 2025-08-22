#ifndef _UART_HANDLER_H
#define _UART_HANDLER_H

// -----------------------------------------------------------------------------

#include <Arduino.h>

// -----------------------------------------------------------------------------

#define SERIAL_RX_BUFFER_SIZE	1024

// -----------------------------------------------------------------------------


class UartHandler
	{
	public:
		UartHandler() { this->initialized = 0; }
		//
		void begin(HardwareSerial* serial);
		void setMutexPtr(uint8_t* mutex_ptr) { this->mutex_ptr = mutex_ptr; }
		//
		void doReceive();
		//
		void sendMessage(const char* message);
		//
		void setPacketDelimiterChars(char start_of_packet_char, char end_of_packet_char) { this->start_of_packet_char = start_of_packet_char; this->end_of_packet_char = end_of_packet_char; }
		//void setTokenCharSeparator(char separator) { this->separator_char = separator; }
		void setTokenCharSeparators(char* separators) { strcpy(this->separator_chars, separators); }
		//void setMessageHandler(void (* onMessageCallback)(String*, int)) { this->onMessageCallback = onMessageCallback; }
		void setMessageHandler(void (*onMessageCallback)(char**, int)) { this->onMessageCallback = onMessageCallback; }
		//
	private:
		HardwareSerial* serial;
		char            start_of_packet_char;
		char            end_of_packet_char;
		char            separator_chars[8];
		char            rxBuffer[SERIAL_RX_BUFFER_SIZE];
		uint16_t        rxBufferPtr;
		byte			reading;
		byte			initialized;
		char* bufferTokens[8];
		//
		uint8_t* mutex_ptr;
		//
		void processLine();
		void (*onMessageCallback)(char**, int);
		//
		uint8_t charStringSplit(char* input, char* separators, char** tokens);
	};


#endif
