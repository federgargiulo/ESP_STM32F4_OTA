#ifndef _UART_HANDLER_H
#define _UART_HANDLER_H

// -----------------------------------------------------------------------------

#include <Arduino.h>
#include "defines.h"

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
		void setPacketTerminationChar(char termination_char) { this->packet_termination_char = termination_char; }
		void setTokenCharSeparators(char* separators) { strcpy(this->separator_chars, separators); }
		void setMessageHandler(void (*onMessageCallback)(char**, int)) { this->onMessageCallback = onMessageCallback; }
		//
	private:
		HardwareSerial* serial;
		char            start_of_packet_char;
		char            end_of_packet_char;
		char            packet_termination_char;
		char            separator_chars[8];
		char            rxBuffer[UART_RX_BUFFER_SIZE];
		uint16_t        rxBufferPtr;
		char            txBuffer[UART_TX_BUFFER_SIZE];
		uint16_t        packetLength;
		byte			reading;
		byte			initialized;
		char* bufferTokens[8];
		//
		uint8_t* mutex_ptr;
		//
		void _processIncomingPacket();
		void (*onMessageCallback)(char**, int);
		//
		uint8_t _charStringSplit(char* input, char* separators, char** tokens);
		//
		uint8_t _computeChecksum(const char* source, uint16_t length);
		bool _validatePacketChecksum();
	};


#endif
