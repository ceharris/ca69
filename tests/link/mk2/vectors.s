
		.import acia_isr
		.import monitor

		.segment "VECTORS"
		.word 0
		.word 0
		.word 0
		.word acia_isr
		.word 0
		.word 0
		.word 0
		.word monitor
