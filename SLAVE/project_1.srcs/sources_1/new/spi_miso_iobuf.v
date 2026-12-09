
module spi_miso_iobuf (
    input  wire miso_data,
    input  wire miso_t,
    output wire miso_feedback,
    inout  wire miso_pin
);

    IOBUF miso_buffer (
        .I  (miso_data),
        .O  (miso_feedback),
        .T  (miso_t),
        .IO (miso_pin)
    );

endmodule
